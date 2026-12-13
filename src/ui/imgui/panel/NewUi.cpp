#include "NewUi.h"
#include "UiSound.h"
#include "UiCommon.h"
#include "UiCursor.h"
#include "UiFont.h"
#include "UiIme.h"
#include "UiInput.h"
#include "UiRender.h"
#include "UiState.h"
#include "UiTheme.h"
#include "UiWidgets.h"
#include "../overlay/UiOverlays.h"

#include "imgui.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <cmath>

namespace NewUi {

    const std::string INPUT_COLOR = "colorField";
    const std::string INPUT_TEXT = "textProp";
    const std::string INPUT_POPUP = "popupSearch";
    const std::string INPUT_SLIDER = "sliderEdit";

    float mouseX;
    float mouseY;
    bool clickConsumed;
    static bool dismissClick = false;
    bool pendingClick;
    bool pendingRelease;
    bool mouseDown;
    static bool clickArmed = false;
    static bool releaseConsumed = false;
    static float armX = 0.0f;
    static float armY = 0.0f;
    static float armW = 0.0f;
    static float armH = 0.0f;
    long long pressSerial;
    long long pickerOpenedPress;
    long long popupOpenedPress;
    bool rightClick;
    bool middleClick;
    std::string draggingSlider;
    std::string sliderEditing;
    bool focusFieldLive = false;
    bool escapePending = false;
    std::vector<std::shared_ptr<TextValue>> tabStops;
    std::vector<std::shared_ptr<TextValue>> lastTabStops;
    float focusFieldX;
    float focusFieldY;
    float focusFieldW;
    float focusFieldH;
    bool drawingOverlay;
    bool drawingDialog;
    bool wheelTaken;
    static float pendingWheelPixelsX = 0.0f;
    static float pendingWheelPixelsY = 0.0f;
    static float frameWheelPixelsX = 0.0f;
    static float frameWheelPixelsY = 0.0f;
    static float sliderScrollAccum = 0.0f;
    static std::string sliderScrollOwner;
    bool overlayActive;
    float overlayX;
    float overlayY;
    float overlayW;
    float overlayH;
    bool nextOverlayActive;
    float nextOverlayX;
    float nextOverlayY;
    float nextOverlayW;
    float nextOverlayH;
    std::string tooltipText;
    float tooltipX;
    float tooltipY;

    bool popupOpen;
    bool popupMulti;
    std::string popupOwner;
    std::string popupSource;
    std::shared_ptr<Choice> popupChoice;
    std::shared_ptr<NumberValue> sliderEditValue;
    float popupAnchorX;
    float popupAnchorY;
    float popupWidth;
    float popupScroll;
    float popupScrollSmooth;
    int popupDragFrom = -1;
    float popupDragGrab;
    std::shared_ptr<NumberValue> hoveredSlider;
    std::shared_ptr<ColorValue> hoveredColor;
    std::string hoveredColorChannel;
    std::string textEditing;
    std::shared_ptr<TextValue> textEditValue;
    std::string scrollDragOwner;
    float scrollDragOffset;
    std::string colorEditing;
    std::shared_ptr<ColorValue> colorEditValue;
    int colorEditingCell = -1;
    std::string colorCopiedOwner;
    long long colorCopiedAt;
    uint32_t colorClipboard;
    bool colorClipboardSet;
    std::string swatchMenuOwner;
    std::shared_ptr<ColorValue> swatchMenuColor;
    float swatchMenuX;
    float swatchMenuY;
    float pickerRectX;
    float pickerRectY;
    float pickerRectW;
    float pickerRectH;
    float swatchRectX;
    float swatchRectY;
    float swatchRectW;
    float swatchRectH;
    float popupRectX;
    float popupRectY;
    float popupRectW;
    float popupRectH;
    bool aboveActive;
    float aboveX;
    float aboveY;
    float aboveW;
    float aboveH;
    bool nextAboveActive;
    float nextAboveX;
    float nextAboveY;
    float nextAboveW;
    float nextAboveH;
    std::string pickerOwner;
    std::shared_ptr<ColorValue> pickerColor;
    float pickerX;
    float pickerY;
    int pickerMode;
    std::string pickerModeOwner;
    std::string menuOwner;
    float menuX;
    float menuY;
    float menuMinWidth = 160.0f;
    std::function<std::vector<std::shared_ptr<MenuItem>>()> menuItems;
    long long popupOpenedFrame;
    long long pickerOpenedFrame;
    long long frameCounter;
    float caretTimer;
    float caretScreenX;
    float caretScreenY;
    float caretScreenH;
    long long caretFrame = -1;
    std::unordered_map<std::string, float> fieldOffset;
    std::string fieldMenuTarget;
    float fieldMenuX;
    float fieldMenuY;
    std::string fieldDragId;
    std::string fieldClickId;
    long long fieldClickAt;
    int fieldClicks;
    static float fieldClickX = 0.0f;
    static float fieldClickY = 0.0f;
    static int fieldWordFrom = 0;
    static int fieldWordTo = 0;
    std::string docHoverTarget;
    std::string docHoverText;
    std::string docHoverNext;
    std::string docHoverNextText;
    float docHoverX;
    float docHoverY;
    float docHoverTime;

    Hooks hooks;

    float limitX() {
        return UiRender::guiWidth() / UiRender::uiScale;
    }

    float limitY() {
        return UiRender::guiHeight() / UiRender::uiScale;
    }

    void pollInput() {
        ImGuiIO& io = ImGui::GetIO();
        escapePending = false;
        for (int button = 0; button < ImGuiMouseButton_COUNT; button++) {
            if (ImGui::IsMouseClicked(button)) {
                onMouseClick(button, 1);
            }
            if (ImGui::IsMouseReleased(button)) {
                onMouseClick(button, 0);
            }
        }
        for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; key++) {
            ImGuiKey imKey = (ImGuiKey) key;
            if ((key >= ImGuiKey_MouseLeft && key <= ImGuiKey_MouseWheelY) ||
                (key >= ImGuiKey_GamepadStart && key <= ImGuiKey_GamepadR3) || key == ImGuiKey_ReservedForModCtrl ||
                key == ImGuiKey_ReservedForModShift || key == ImGuiKey_ReservedForModAlt ||
                key == ImGuiKey_ReservedForModSuper) {
                continue;
            }
            if (ImGui::IsKeyPressed(imKey, false)) {
                bool taken = onKeyPress(key, 1);
                if (key == ImGuiKey_Escape) {
                    escapePending = !taken;
                }
            } else if (ImGui::IsKeyPressed(imKey, true)) {
                onKeyRepeat(key);
            }
        }
        std::string committed = UiIme::takeCommitted();
        if (!committed.empty() && !UiInput::focused.empty()) {
            for (char32_t c : Ui::decode(committed)) {
                UiInput::charTyped(UiInput::focused, c);
            }
        }
        for (int i = 0; i < io.InputQueueCharacters.Size; i++) {
            ImWchar c = io.InputQueueCharacters[i];
            if (c != 0) {
                onCharTyped((char32_t) c);
            }
        }
        wheelTaken = false;
        if (io.MouseWheel != 0.0f) {
            onMouseScroll(io.MouseWheel);
        }
        if (frameWheelPixelsY != 0.0f) {
            onMouseScrollPixels(frameWheelPixelsY);
        }
    }

    bool onMouseScroll(double amount) {
        if (UiOverlays::scroll(amount)) {
            wheelTaken = true;
            return true;
        }
        if (hoveredSlider != nullptr) {
            hoveredSlider->nudge(amount);
            return true;
        }
        return false;
    }

    bool onMouseScrollPixels(float amount) {
        if (UiOverlays::scrollPixels(amount)) {
            wheelTaken = true;
            return true;
        }
        if (hoveredSlider != nullptr) {
            if (hoveredSlider->owner != sliderScrollOwner ||
                (sliderScrollAccum != 0.0f && (sliderScrollAccum > 0.0f) != (amount > 0.0f))) {
                sliderScrollOwner = hoveredSlider->owner;
                sliderScrollAccum = 0.0f;
            }
            sliderScrollAccum += amount;
            constexpr float STEP_PIXELS = 30.0f;
            while (std::fabs(sliderScrollAccum) >= STEP_PIXELS) {
                float dir = sliderScrollAccum > 0.0f ? 1.0f : -1.0f;
                hoveredSlider->nudge(dir);
                sliderScrollAccum -= dir * STEP_PIXELS;
            }
            return true;
        }
        sliderScrollAccum = 0.0f;
        sliderScrollOwner.clear();
        return false;
    }

    void setPreciseWheel(float x, float y) {
        pendingWheelPixelsX = x;
        pendingWheelPixelsY = y;
    }

    bool hasPendingPreciseWheel() {
        return pendingWheelPixelsX != 0.0f || pendingWheelPixelsY != 0.0f;
    }

    float wheel() {
        return wheelTaken && !drawingOverlay && !drawingDialog ? 0.0f : ImGui::GetIO().MouseWheel;
    }

    float wheelPixels() {
        return wheelTaken && !drawingOverlay && !drawingDialog ? 0.0f : frameWheelPixelsY;
    }

    float wheelPixelsX() {
        return wheelTaken && !drawingOverlay && !drawingDialog ? 0.0f : frameWheelPixelsX;
    }

    bool takeEscape() {
        bool pending = escapePending && !popupOpen && UiOverlays::isEmpty() && textEditing.empty();
        escapePending = false;
        return pending;
    }

    void beginFrame() {
        ImGuiIO& io = ImGui::GetIO();
        lastTabStops.swap(tabStops);
        tabStops.clear();
        UiFont::ensureBaseFonts();
        mouseX = io.MousePos.x / UiRender::unit() / UiRender::uiScale;
        mouseY = io.MousePos.y / UiRender::unit() / UiRender::uiScale;
        if ((io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f) && rawHit(0.0f, 0.0f, limitX(), limitY())) {
            UiSound::warmup();
        }
        float layoutUnit = UiRender::unit() * UiRender::uiScale;
        if (layoutUnit <= 0.0f) {
            layoutUnit = 1.0f;
        }
        frameWheelPixelsX = pendingWheelPixelsX / layoutUnit;
        frameWheelPixelsY = pendingWheelPixelsY / layoutUnit;
        pendingWheelPixelsX = 0.0f;
        pendingWheelPixelsY = 0.0f;
        pollInput();
        frameCounter++;
        caretTimer += UiRender::deltaTime();
        docHoverNext.clear();
        docHoverNextText.clear();
        if (hoveredSlider == nullptr) {
            sliderScrollAccum = 0.0f;
            sliderScrollOwner.clear();
        }
        hoveredSlider = nullptr;
        hoveredColor = nullptr;
        hoveredColorChannel.clear();
        mouseX = io.MousePos.x / UiRender::unit() / UiRender::uiScale;
        mouseY = io.MousePos.y / UiRender::unit() / UiRender::uiScale;
        clickConsumed = false;
        bool focusLive = focusFieldLive;
        focusFieldLive = false;
        if ((pendingClick || rightClick) && !fieldMenuTarget.empty() &&
            !UiOverlays::fieldMenu->contains(mouseX, mouseY)) {
            UiOverlays::close(UiOverlays::fieldMenu);
        }
        if ((pendingClick || rightClick) && !UiInput::focused.empty() && fieldMenuTarget.empty() &&
            !(focusLive && rawHit(focusFieldX, focusFieldY, focusFieldW, focusFieldH))) {
            releaseInput(UiInput::focused);
        }
        overlayActive = nextOverlayActive;
        overlayX = nextOverlayX;
        overlayY = nextOverlayY;
        overlayW = nextOverlayW;
        overlayH = nextOverlayH;
        nextOverlayActive = false;
        aboveActive = nextAboveActive;
        aboveX = nextAboveX;
        aboveY = nextAboveY;
        aboveW = nextAboveW;
        aboveH = nextAboveH;
        nextAboveActive = false;
        if (overlaysEnabled) {
            UiOverlays::beginFrame();
        }
        bool outside = overlaysEnabled && !UiOverlays::isEmpty() && !UiOverlays::blocks(mouseX, mouseY);
        dismissClick = pendingClick && outside;
        if (dismissClick) {
            clickConsumed = true;
        } else if (rightClick && outside) {
            UiOverlays::closeAll();
        }
    }

    bool overlaysEnabled = true;

    FrameState saveFrameState() {
        FrameState s;
        s.overlayActive = overlayActive;
        s.overlayX = overlayX;
        s.overlayY = overlayY;
        s.overlayW = overlayW;
        s.overlayH = overlayH;
        s.nextOverlayActive = nextOverlayActive;
        s.nextOverlayX = nextOverlayX;
        s.nextOverlayY = nextOverlayY;
        s.nextOverlayW = nextOverlayW;
        s.nextOverlayH = nextOverlayH;
        s.aboveActive = aboveActive;
        s.aboveX = aboveX;
        s.aboveY = aboveY;
        s.aboveW = aboveW;
        s.aboveH = aboveH;
        s.nextAboveActive = nextAboveActive;
        s.nextAboveX = nextAboveX;
        s.nextAboveY = nextAboveY;
        s.nextAboveW = nextAboveW;
        s.nextAboveH = nextAboveH;
        s.focusFieldLive = focusFieldLive;
        s.focusFieldX = focusFieldX;
        s.focusFieldY = focusFieldY;
        s.focusFieldW = focusFieldW;
        s.focusFieldH = focusFieldH;
        s.mouseDown = mouseDown;
        s.clickArmed = clickArmed;
        s.armX = armX;
        s.armY = armY;
        s.armW = armW;
        s.armH = armH;
        s.draggingSlider = draggingSlider;
        s.scrollDragOwner = scrollDragOwner;
        s.tooltipText = tooltipText;
        s.tooltipX = tooltipX;
        s.tooltipY = tooltipY;
        s.tooltipWaiting = tooltipWaiting;
        s.tooltipWaited = tooltipWaited;
        return s;
    }

    void restoreFrameState(const FrameState& s) {
        overlayActive = s.overlayActive;
        overlayX = s.overlayX;
        overlayY = s.overlayY;
        overlayW = s.overlayW;
        overlayH = s.overlayH;
        nextOverlayActive = s.nextOverlayActive;
        nextOverlayX = s.nextOverlayX;
        nextOverlayY = s.nextOverlayY;
        nextOverlayW = s.nextOverlayW;
        nextOverlayH = s.nextOverlayH;
        aboveActive = s.aboveActive;
        aboveX = s.aboveX;
        aboveY = s.aboveY;
        aboveW = s.aboveW;
        aboveH = s.aboveH;
        nextAboveActive = s.nextAboveActive;
        nextAboveX = s.nextAboveX;
        nextAboveY = s.nextAboveY;
        nextAboveW = s.nextAboveW;
        nextAboveH = s.nextAboveH;
        focusFieldLive = s.focusFieldLive;
        focusFieldX = s.focusFieldX;
        focusFieldY = s.focusFieldY;
        focusFieldW = s.focusFieldW;
        focusFieldH = s.focusFieldH;
        mouseDown = s.mouseDown;
        clickArmed = s.clickArmed;
        armX = s.armX;
        armY = s.armY;
        armW = s.armW;
        armH = s.armH;
        draggingSlider = s.draggingSlider;
        scrollDragOwner = s.scrollDragOwner;
        tooltipText = s.tooltipText;
        tooltipX = s.tooltipX;
        tooltipY = s.tooltipY;
        tooltipWaiting = s.tooltipWaiting;
        tooltipWaited = s.tooltipWaited;
    }

    void endFrame() {
        drawingOverlay = true;
        if (overlaysEnabled) {
            UiOverlays::drawAll();
            docLayer();
        }
        tooltipLayer();
        drawingOverlay = false;
        if (overlaysEnabled && pendingClick && (dismissClick || !clickConsumed) &&
            !UiOverlays::dismiss(mouseX, mouseY)) {
            closeAllOverlays();
        }
        dismissClick = false;
        pendingClick = false;
        if (pendingRelease) {
            clickArmed = false;
        }
        pendingRelease = false;
        releaseConsumed = false;
        rightClick = false;
        middleClick = false;
        frameWheelPixelsX = 0.0f;
        frameWheelPixelsY = 0.0f;
        UiRender::flush();
        UiCursor::apply();
        UiSound::flush();
    }

    void render(const std::function<void()>& content) {
        beginFrame();
        if (content) {
            content();
        }
        endFrame();
    }

    bool hit(float x, float y, float w, float h) {
        if (!rawHit(x, y, w, h)) {
            return false;
        }
        if (drawingOverlay) {
            return UiOverlays::drawing == nullptr || !UiOverlays::blocks(mouseX, mouseY);
        }
        return !overlayBlocks(mouseX, mouseY) && (!overlaysEnabled || !UiOverlays::blocks(mouseX, mouseY));
    }

    bool rawHit(float x, float y, float w, float h) {
        return mouseX >= x && mouseX <= x + w && mouseY >= y && mouseY <= y + h;
    }

    bool overlayCoversMouse() {
        return aboveActive && mouseX >= aboveX && mouseX <= aboveX + aboveW && mouseY >= aboveY &&
                mouseY <= aboveY + aboveH;
    }

    void markAbove(float x, float y, float w, float h) {
        if (!nextAboveActive) {
            nextAboveActive = true;
            nextAboveX = x;
            nextAboveY = y;
            nextAboveW = w;
            nextAboveH = h;
            return;
        }
        float x0 = std::min(nextAboveX, x);
        float y0 = std::min(nextAboveY, y);
        float x1 = std::max(nextAboveX + nextAboveW, x + w);
        float y1 = std::max(nextAboveY + nextAboveH, y + h);
        nextAboveX = x0;
        nextAboveY = y0;
        nextAboveW = x1 - x0;
        nextAboveH = y1 - y0;
    }

    bool overlayBlocks(float x, float y) {
        return overlayActive && x >= overlayX && x <= overlayX + overlayW && y >= overlayY && y <= overlayY + overlayH;
    }

    void markOverlayUnion(float x, float y, float w, float h) {
        if (!nextOverlayActive) {
            markOverlay(x, y, w, h);
            return;
        }
        float x0 = std::min(nextOverlayX, x);
        float y0 = std::min(nextOverlayY, y);
        float x1 = std::max(nextOverlayX + nextOverlayW, x + w);
        float y1 = std::max(nextOverlayY + nextOverlayH, y + h);
        UiOverlays::mark(x, y, w, h);
        nextOverlayX = x0;
        nextOverlayY = y0;
        nextOverlayW = x1 - x0;
        nextOverlayH = y1 - y0;
    }

    void markOverlay(float x, float y, float w, float h) {
        UiOverlays::mark(x, y, w, h);
        nextOverlayActive = true;
        nextOverlayX = x;
        nextOverlayY = y;
        nextOverlayW = w;
        nextOverlayH = h;
    }

    // There are no widget ids, so the press remembers its point and the size of the area that took it. On release,
    // only an area of that size that still holds the press point fires: a nested area (a row around its button) and
    // a neighbour of the same size (the next row) never fire for a press that began on another area.
    ClickPhase clickPhase(float x, float y, float w, float h) {
        if (!hit(x, y, w, h)) {
            return ClickPhase::None;
        }
        if (pendingClick && !clickConsumed) {
            clickConsumed = true;
            clickArmed = true;
            armX = mouseX;
            armY = mouseY;
            armW = w;
            armH = h;
            return ClickPhase::Down;
        }
        if (pendingRelease && !releaseConsumed && std::fabs(w - armW) < 1.0f && std::fabs(h - armH) < 1.0f &&
            pressedIn(x, y, w, h)) {
            releaseConsumed = true;
            UiSound::requestDefault();
            return ClickPhase::Up;
        }
        return ClickPhase::None;
    }

    bool click(float x, float y, float w, float h) {
        return clickPhase(x, y, w, h) == ClickPhase::Up;
    }

    bool press(float x, float y, float w, float h) {
        if (!pendingClick || clickConsumed || !hit(x, y, w, h)) {
            return false;
        }
        clickConsumed = true;
        return true;
    }

    bool pressedIn(float x, float y, float w, float h) {
        return clickArmed && armX >= x && armX <= x + w && armY >= y && armY <= y + h;
    }

    void closeAllOverlays() {
        if (hooks.onCloseAllOverlays) {
            hooks.onCloseAllOverlays();
        }
        UiOverlays::closeAll();
        cancelColorEdit();
        commitTextEdit();
        sliderEditing.clear();
        docHoverTarget.clear();
        docHoverNext.clear();
        docHoverTime = 0;
        UiInput::blur();
    }

    float fieldScroll(const std::string& id, float room, int family, float size, bool focused) {
        return fieldScroll(id, room, family, size, focused, UiInput::shown(id), UiInput::caret(id));
    }

    float fieldScroll(const std::string& id, float room, int family, float size, bool focused, const std::string& value,
                      int caret) {
        float total = UiFont::width(value, family, size);
        if (!focused || total <= room) {
            fieldOffset[id] = 0.0f;
            return 0.0f;
        }
        auto stored = fieldOffset.find(id);
        float offset = stored == fieldOffset.end() ? 0.0f : stored->second;
        float caretX = UiFont::width(Ui::substring(value, 0, caret), family, size);
        if (caretX - offset > room - 6) {
            offset = caretX - room + 6;
        }
        if (caretX - offset < 6) {
            offset = caretX - 6;
        }
        offset = UiRender::clamp(offset, 0, std::max(0.0f, total - room));
        fieldOffset[id] = offset;
        return offset;
    }

    std::string fitControl(const std::string& label, float available) {
        return UiFont::fitEnd(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, available);
    }

    std::string fit(const std::string& label, float available) {
        return UiFont::fitEnd(label, UiFont::MEDIUM, UiWidgets::TEXT_BODY, available);
    }

    void commitSliderEdit(const std::string& id) {
        (void) id;
        double parsed = 0;
        if (Ui::parseDouble(UiInput::get(INPUT_SLIDER), parsed)) {
            if (sliderEditValue != nullptr) {
                sliderEditValue->set(std::max(sliderEditValue->min(), std::min(sliderEditValue->max(), parsed)));
            }
        }
        sliderEditValue = nullptr;
        sliderEditing.clear();
        UiInput::set(INPUT_SLIDER, "");
        if (UiInput::isFocused(INPUT_SLIDER)) {
            UiInput::blur();
        }
    }

    std::string formatNumber(double value) {
        return Ui::javaFixed(value, 1);
    }

    std::string formatStep(double value, double step) {
        int decimals = step <= 0 ? 2 : std::max(0, std::min(4, Ui::decimalScale(step)));
        if (decimals == 0) {
            return std::to_string(Ui::roundl(value));
        }
        return Ui::javaFixed(value, decimals);
    }

    std::string formatValue(NumberValue& value) {
        return formatRaw(value) + value.suffix();
    }

    std::string formatRaw(NumberValue& value) {
        double step = value.step();
        return formatStep(value.get(), step <= 0 ? 1.0 : step);
    }

    std::string formatCompact(double value) {
        if (std::fabs(value - (double) Ui::roundl(value)) < 0.001) {
            return std::to_string(Ui::roundl(value));
        }
        return Ui::javaFixed(value, 1);
    }

    void beginSliderEdit(const std::string& id, const std::string& value) {
        sliderEditValue = nullptr;
        sliderEditing = id;
        UiInput::set(INPUT_SLIDER, value);
        UiInput::focus(INPUT_SLIDER, 10);
        UiInput::select(INPUT_SLIDER, value);
    }

    void beginTextEdit(const std::shared_ptr<TextValue>& target) {
        commitTextEdit();
        textEditing = target->owner;
        textEditValue = target;
        if (target->secret()) {
            UiInput::secrets.insert(INPUT_TEXT);
        }
        std::string value = target->get();
        UiInput::set(INPUT_TEXT, value);
        UiInput::focus(INPUT_TEXT, target->maxLength());
        UiInput::select(INPUT_TEXT, value);
    }

    void beginTextEditAt(const std::shared_ptr<TextValue>& target, float textX, int family, float size) {
        beginTextEdit(target);
        UiInput::moveCaret(INPUT_TEXT, caretIndexAt(INPUT_TEXT, textX, mouseX, family, size), false);
        fieldDragId = INPUT_TEXT;
        fieldClickId = INPUT_TEXT;
        fieldClickAt = Ui::millis();
        fieldClickX = mouseX;
        fieldClickY = mouseY;
        fieldClicks = 1;
    }

    void tabStop(const std::shared_ptr<TextValue>& value) {
        tabStops.push_back(value);
    }

    void focusAdjacent(int step) {
        const std::vector<std::shared_ptr<TextValue>>& stops = lastTabStops.empty() ? tabStops : lastTabStops;
        int count = (int) stops.size();
        for (int i = 0; i < count; i++) {
            if (stops[i]->owner != textEditing) {
                continue;
            }
            std::shared_ptr<TextValue> next = stops[(i + step + count) % count];
            if (next->owner != textEditing) {
                beginTextEdit(next);
            }
            return;
        }
    }

    void cancelTextEdit() {
        textEditing.clear();
        textEditValue = nullptr;
        UiInput::secrets.erase(INPUT_TEXT);
        UiInput::set(INPUT_TEXT, "");
        if (UiInput::isFocused(INPUT_TEXT)) {
            UiInput::blur();
        }
    }

    void commitTextEdit() {
        std::shared_ptr<TextValue> target = textEditValue;
        std::string value = UiInput::get(INPUT_TEXT);
        cancelTextEdit();
        if (target != nullptr) {
            target->set(target->secret() ? value : Ui::trim(value));
        }
    }

    bool ctrlDown() {
        return ImGui::GetIO().KeyCtrl;
    }

    bool onKeyPress(int key, int action) {
        if (action == 0) {
            return false;
        }
        if (hooks.keyPress && hooks.keyPress(key)) {
            return true;
        }
        std::string target = UiInput::focused;
        if (target.empty()) {
            return false;
        }
        if (key == ImGuiKey_Tab && target == INPUT_TEXT) {
            focusAdjacent(ImGui::GetIO().KeyShift ? -1 : 1);
            return true;
        }
        if (key == ImGuiKey_Enter || key == ImGuiKey_KeypadEnter) {
            commitInput(target);
            return true;
        }
        if (key == ImGuiKey_Escape && target == INPUT_COLOR) {
            cancelColorEdit();
            return true;
        }
        if (key == ImGuiKey_Escape && target == INPUT_TEXT) {
            cancelTextEdit();
            return true;
        }
        if (!fieldMenuTarget.empty()) {
            fieldMenuTarget.clear();
        }
        UiInput::keyPressed(target, key);
        return true;
    }

    bool onKeyRepeat(int key) {
        std::string target = UiInput::focused;
        if (target.empty()) {
            return false;
        }
        if (key == ImGuiKey_Backspace || key == ImGuiKey_Delete || key == ImGuiKey_LeftArrow ||
            key == ImGuiKey_RightArrow) {
            UiInput::keyPressed(target, key);
        }
        return true;
    }

    bool onCharTyped(char32_t typed) {
        if (hooks.charTyped && hooks.charTyped(typed)) {
            return true;
        }
        std::string target = UiInput::focused;
        if (target.empty()) {
            return false;
        }
        if (ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyAlt) {
            return false;
        }
        return UiInput::charTyped(target, typed);
    }

    void commitInput(const std::string& target) {
        if (target == INPUT_TEXT) {
            commitTextEdit();
            return;
        }
        if (target == INPUT_COLOR) {
            commitColorEdit();
            return;
        }
        if (target == INPUT_SLIDER) {
            if (!sliderEditing.empty()) {
                commitSliderEdit(sliderEditing);
            }
            return;
        }
        if (hooks.commitInput) {
            hooks.commitInput(target);
            return;
        }
        UiInput::blur();
    }

    void releaseInput(const std::string& target) {
        if (target == INPUT_TEXT) {
            commitTextEdit();
        } else if (target == INPUT_COLOR) {
            commitColorEdit();
        } else if (target == INPUT_SLIDER && !sliderEditing.empty()) {
            commitSliderEdit(sliderEditing);
        } else if (hooks.releaseInput && hooks.releaseInput(target)) {
            return;
        } else {
            UiInput::blur();
        }
    }

    void drawSelection(const std::string& id, float x, float y, float h, int family, float size) {
        if (!UiInput::hasSelection(id)) {
            return;
        }
        std::string value = UiInput::shown(id);
        float from = UiFont::width(Ui::substring(value, 0, UiInput::selectionStart(id)), family, size);
        float to = UiFont::width(Ui::substring(value, 0, UiInput::selectionEnd(id)), family, size);
        UiRender::roundRect(x + from - 1, y, to - from + 2, h, 2.0f, UiTheme::selection());
    }

    void drawCaret(const std::string& id, float x, float y, float h, int family, float size) {
        float at = UiFont::width(Ui::substring(UiInput::shown(id), 0, UiInput::caret(id)), family, size);
        drawCaretAt(x + at, y, h, false);
    }

    void drawCaretAt(float x, float y, float h, bool steady) {
        float unit = UiRender::unit();
        caretScreenX = UiRender::transformX(x) * unit;
        caretScreenY = UiRender::transformY(y) * unit;
        caretScreenH = UiRender::transformW(h) * unit;
        caretFrame = frameCounter;
        if (!steady && ((long long) (caretTimer * 1.6f)) % 2 != 0) {
            return;
        }
        UiRender::roundRect(x, y, 1.2f, h, 0, UiTheme::textPrimary());
    }

    int caretIndexAt(const std::string& id, float textX, float pointerX, int family, float size) {
        std::string value = UiInput::shown(id);
        float best = std::fabs(pointerX - textX);
        int index = 0;
        int length = Ui::length(value);
        for (int i = 1; i <= length; i++) {
            float distance = std::fabs(pointerX - (textX + UiFont::width(Ui::substring(value, 0, i), family, size)));
            if (distance < best) {
                best = distance;
                index = i;
            }
        }
        return index;
    }

    void fieldMouse(const std::string& id, float x, float y, float w, float h, float textX, int family, float size,
                    int maxLength) {
        bool inside = hit(x, y, w, h);
        if (inside) {
            UiCursor::text();
        }
        if (UiInput::isFocused(id)) {
            focusFieldLive = true;
            focusFieldX = x;
            focusFieldY = y;
            focusFieldW = w;
            focusFieldH = h;
        }
        if (rightClick && inside) {
            rightClick = false;
            if (!UiInput::isFocused(id)) {
                int keepCaret = UiInput::caret(id);
                int keepAnchor = UiInput::anchor(id);
                UiInput::focus(id, maxLength);
                UiInput::selectRange(id, keepAnchor, keepCaret);
            }
            int index = caretIndexAt(id, textX, mouseX, family, size);
            if (index < UiInput::selectionStart(id) || index > UiInput::selectionEnd(id)) {
                UiInput::moveCaret(id, index, false);
            }
            UiOverlays::open(UiOverlays::fieldMenu);
            fieldMenuTarget = id;
            fieldMenuX = mouseX;
            fieldMenuY = mouseY;
            UiState::remove("fieldMenu#open");
            return;
        }
        if (pendingClick && !clickConsumed && !rightClick && inside) {
            clickConsumed = true;
            pendingClick = false;
            UiInput::focus(id, maxLength);
            int index = caretIndexAt(id, textX, mouseX, family, size);
            long long now = Ui::millis();
            bool sameSpot = id == fieldClickId && now - fieldClickAt < 500 && std::fabs(mouseX - fieldClickX) < 5.0f &&
                    std::fabs(mouseY - fieldClickY) < 5.0f;
            fieldClickAt = now;
            fieldClickId = id;
            fieldClickX = mouseX;
            fieldClickY = mouseY;
            fieldClicks = sameSpot ? fieldClicks + 1 : 1;
            fieldDragId = id;
            if (fieldClicks >= 3) {
                UiInput::selectAll(id);
            } else if (fieldClicks == 2) {
                UiInput::selectWordAt(id, index);
                fieldWordFrom = UiInput::selectionStart(id);
                fieldWordTo = UiInput::selectionEnd(id);
            } else {
                UiInput::moveCaret(id, index, UiInput::shiftDown());
            }
            return;
        }
        if (!fieldDragId.empty() && fieldDragId == id) {
            if (!mouseDown) {
                fieldDragId.clear();
            } else if (fieldClicks == 2 && UiInput::secrets.count(id) == 0) {
                int index = caretIndexAt(id, textX, mouseX, family, size);
                auto [from, to] = UiInput::wordAt(id, std::max(0, index < fieldWordFrom ? index : index - 1));
                if (index < fieldWordFrom) {
                    UiInput::selectRange(id, fieldWordTo, std::min(from, fieldWordFrom));
                } else {
                    UiInput::selectRange(id, fieldWordFrom, std::max(to, fieldWordTo));
                }
            } else if (fieldClicks == 1) {
                UiInput::moveCaret(id, caretIndexAt(id, textX, mouseX, family, size), true);
            }
        }
    }

    void fieldMenuLayer() {
        float open = UiState::motionFrom("fieldMenu#open", !fieldMenuTarget.empty() ? 1.0f : 0.0f, 12.0f, 0.0f);
        if (open < 0.002f || fieldMenuTarget.empty()) {
            return;
        }
        std::string id = fieldMenuTarget;
        const I18n::key_id optionKeys[] = {
                I18n::key("common.undo"),
                I18n::key("ui.panel.edit.redo"),
                I18n::key("ui.panel.edit.cut"),
                I18n::key("common.copy"),
                I18n::key("ui.panel.edit.paste"),
                I18n::key("common.delete"),
                I18n::key("ui.panel.edit.select_all"),
        };
        std::string options[7];
        for (int i = 0; i < 7; i++) {
            options[i] = std::string(I18n::tr(optionKeys[i]));
        }
        const char* shortcuts[] = {"Ctrl+Z", "Ctrl+Y", "Ctrl+X", "Ctrl+C", "Ctrl+V", "", "Ctrl+A"};
        bool selected = UiInput::hasSelection(id);
        bool enabled[] = {UiInput::canUndo(id),
                          UiInput::canRedo(id),
                          selected,
                          selected,
                          !UiInput::filterAllowed(UiInput::clipboard()).empty(),
                          selected,
                          !UiInput::get(id).empty()};

        float rowH = 30.0f;
        float padding = 5.0f;
        float labelW = 0;
        float shortcutW = 0;
        for (int i = 0; i < 7; i++) {
            labelW = std::max(labelW, UiFont::width(options[i], UiFont::MEDIUM, UiWidgets::TEXT_CONTROL));
            shortcutW = std::max(shortcutW, UiFont::width(shortcuts[i], UiFont::MEDIUM, UiWidgets::TEXT_CAPTION));
        }
        float sizeX = 22 + labelW + 26 + shortcutW + 18;
        float sizeY = 7 * rowH + padding * 2 + 10;
        float lx = limitX();
        float ly = limitY();
        float px = UiRender::clamp(fieldMenuX, 6.0f, std::max(6.0f, lx - sizeX - 6.0f));
        float py = fieldMenuY + sizeY > ly - 6.0f ? fieldMenuY - sizeY : fieldMenuY;
        py = UiRender::clamp(py, 6.0f, std::max(6.0f, ly - sizeY - 6.0f));

        float eased = 1.0f - (float) std::pow(1.0f - open, 3.0);
        float savedAlpha = UiRender::alphaMul;
        float savedScale = UiRender::scaleFactor;
        float savedPivotX = UiRender::pivotX;
        float savedPivotY = UiRender::pivotY;
        UiRender::alphaMul = savedAlpha * open;
        UiRender::scaleFactor = savedScale * UiRender::lerp(0.965f, 1.0f, eased);
        UiRender::pivotX = px * UiRender::uiScale;
        UiRender::pivotY = py * UiRender::uiScale;

        UiWidgets::menuPanel(px, py, sizeX, sizeY);
        markOverlayUnion(px, py, sizeX, sizeY);
        markAbove(px, py, sizeX, sizeY);

        float cursor = py + padding;
        for (int i = 0; i < 7; i++) {
            if (i == 2 || i == 6) {
                UiRender::hLine(px + 10, px + sizeX - 10, cursor + 2.5f, UiTheme::divider());
                cursor += 5;
            }
            bool rowHover = enabled[i] && hit(px, cursor, sizeX, rowH);
            UiWidgets::menuRowHover("fieldMenu#row" + std::to_string(i), px, cursor, sizeX, rowH, rowHover);
            UiRender::textY(options[i], px + 22, cursor, rowH,
                            enabled[i] ? UiTheme::textPrimary() : UiTheme::textFaint(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
            if (shortcuts[i][0] != '\0') {
                float sw = UiFont::width(shortcuts[i], UiFont::MEDIUM, UiWidgets::TEXT_CAPTION);
                UiRender::textY(shortcuts[i], px + sizeX - 18 - sw, cursor, rowH, UiTheme::textFaint(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CAPTION);
            }
            if (enabled[i] && click(px, cursor, sizeX, rowH)) {
                fieldAction(id, i);
                fieldMenuTarget.clear();
            }
            cursor += rowH;
        }

        UiRender::alphaMul = savedAlpha;
        UiRender::scaleFactor = savedScale;
        UiRender::pivotX = savedPivotX;
        UiRender::pivotY = savedPivotY;
    }

    void fieldAction(const std::string& id, int index) {
        if (index == 0) {
            UiInput::undo(id);
        } else if (index == 1) {
            UiInput::redo(id);
        } else if (index == 2) {
            UiInput::cut(id);
        } else if (index == 3) {
            UiInput::copy(id);
        } else if (index == 4) {
            UiInput::paste(id);
        } else if (index == 5) {
            UiInput::snapshot(id, false);
            UiInput::deleteSelection(id);
        } else {
            UiInput::selectAll(id);
        }
    }

    bool onMouseClick(int button, int action) {
        if (action == 1) {
            UiSound::warmup();
        }
        if (button == 0) {
            if (action == 1) {
                pendingClick = true;
                mouseDown = true;
                clickArmed = false;
                pressSerial++;
            } else if (action == 0) {
                pendingRelease = true;
                mouseDown = false;
                draggingSlider.clear();
                scrollDragOwner.clear();
            }
        } else if (button == 1 && action == 1) {
            rightClick = true;
        } else if (button == 2 && action == 1) {
            middleClick = true;
        }
        return true;
    }
}
