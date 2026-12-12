#pragma once
#include "ui/exui/Window.h"
#include "ui/exui/Layout.h"
#include <initializer_list>
#include <map>
#include <span>
#include <stdexcept>
#include <string_view>

namespace exui {

    enum class ControlKind {
        None, // reserves an id without creating a widget
        Button,
        ImageButton,
        Label,
        Hyperlink,
        Edit,
        Combo,
        Radio,
        Check,
        Progress,
        Group,
        List,
    };

    // Minimal 8-byte entry for controls that use default bounds, font, colors and flags.
    struct BasicControl {
        uint32_t id;
        ControlKind kind;
    };

    // One control of a window built from a table. Trivially copyable so static tables live in .rdata.
    struct ControlSpec {
        uint32_t id;
        ControlKind kind;
        Gdiplus::Rect bounds{};
        std::wstring_view caption{};
        std::wstring_view font = L"宋体";
        float fontSize = 12;
        int fontStyle = 0;
        Gdiplus::ARGB textColor = 0xEC000000;
        Gdiplus::ARGB glowColor = 0;
        bool visible = true, enabled = true;
        float glowScale = 3;
        bool autoTextColor = false;
    };

    // A window whose controls are addressed by id. Button and hyperlink clicks
    // arrive in OnAction, combo and list selections in OnSelection; neither is
    // called once the window is being destroyed.
    class Form : public Window {
    public:
        Form();

        Widget* FindControl(uint32_t id) const;
        template <class T>
        T& Control(uint32_t id) const {
            auto* widget = FindControl(id);
            auto* result = widget ? widget->As<T>() : nullptr;
            if (!result) throw std::out_of_range("exui::Form control id or type");
            return *result;
        }
        // Caption of any control; SetText edits an EditBox's text.
        std::wstring Text(uint32_t id) const;
        void SetText(uint32_t id, std::wstring text);
        // A no-op for unchanged text, preserving an edit box's caret and history.
        void UpdateText(uint32_t id, const std::wstring& text);
        void UpdateOptions(uint32_t id, const std::vector<std::wstring>& options, int selected);
        bool Checked(uint32_t id) const;
        void SetChecked(uint32_t id, bool checked);
        // Clicks an enabled, visible control through the same path as the mouse.
        void Click(uint32_t id);
        // Control activated when Enter is not consumed by the focused widget (0 disables).
        void SetDefaultAction(uint32_t id) noexcept {
            m_defaultAction = id;
        }

    protected:
        // Arranges controls automatically after window size/DPI changes. The
        // margins are left, top, right and bottom in logical pixels.
        void SetLayout(Layout layout, RECT margins = {});
        // Creates the widget for spec, or returns null for ControlKind::None.
        Widget* AddControl(const ControlSpec& spec);
        void AddControls(std::span<const ControlSpec> specs);
        void AddControls(std::span<const BasicControl> controls);
        Widget& AddControl(uint32_t id, std::shared_ptr<Widget> widget);
        // Makes the controls children of parent; they keep their place in the window.
        void MoveInto(uint32_t parent, std::initializer_list<uint32_t> ids);
        // The same for a parent that is no control, such as the content of a ScrollPanel.
        void MoveInto(Widget& parent, std::initializer_list<uint32_t> ids);
        // Radio buttons uncheck each other only within their group.
        void GroupRadios(std::initializer_list<uint32_t> ids);

        virtual void OnAction(uint32_t) {}
        virtual void OnSelection(uint32_t, int) {}
        void OnResized() override;
        LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp) override;

    private:
        void ArrangeControls();
        void Dispatch(Widget* widget);
        void MoveInto(Widget& parent, Widget* child);
        std::map<uint32_t, std::shared_ptr<Widget>> m_controls;
        std::optional<Layout> m_layout;
        RECT m_layoutMargins{};
        uint32_t m_defaultAction = 0;
        bool m_destroyed = false;
    };

} // namespace exui
