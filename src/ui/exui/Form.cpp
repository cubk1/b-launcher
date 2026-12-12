#include "ui/exui/Form.h"
#include "ui/exui/widgets/Button.h"
#include "ui/exui/widgets/CheckRadio.h"
#include "ui/exui/widgets/ComboBox.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/GroupBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/widgets/ProgressBar.h"

namespace exui {
    namespace {
        std::shared_ptr<Widget> MakeWidget(ControlKind kind) {
            switch (kind) {
                case ControlKind::Button: return std::make_shared<Button>();
                case ControlKind::ImageButton: return std::make_shared<ImageButton>();
                case ControlKind::Label: return std::make_shared<Label>();
                case ControlKind::Hyperlink: return std::make_shared<Hyperlink>();
                case ControlKind::Edit: return std::make_shared<EditBox>();
                case ControlKind::Combo: return std::make_shared<ComboBox>();
                case ControlKind::Radio: return std::make_shared<RadioButton>();
                case ControlKind::Check: return std::make_shared<CheckBox>();
                case ControlKind::Progress: return std::make_shared<ProgressBar>();
                case ControlKind::Group: return std::make_shared<GroupBox>();
                case ControlKind::List: return std::make_shared<ListView>();
                case ControlKind::None: break;
            }
            return nullptr;
        }
    } // namespace

    Form::Form() {
        OnButtonClicked = [this](Widget* widget) { Dispatch(widget); };
        OnHyperlinkClicked = [this](Widget* widget) { Dispatch(widget); };
    }

    Widget* Form::FindControl(uint32_t id) const {
        const auto at = m_controls.find(id);
        return at == m_controls.end() ? nullptr : at->second.get();
    }

    std::wstring Form::Text(uint32_t id) const {
        auto* widget = FindControl(id);
        return widget ? widget->GetCaption() : L"";
    }

    void Form::SetText(uint32_t id, std::wstring text) {
        auto* widget = FindControl(id);
        if (!widget) return;
        if (auto* edit = widget->As<EditBox>())
            edit->SetText(std::move(text));
        else
            widget->SetCaption(std::move(text));
    }

    void Form::UpdateText(uint32_t id, const std::wstring& text) {
        if (auto* widget = FindControl(id); widget && widget->GetCaption() != text) SetText(id, text);
    }

    void Form::UpdateOptions(uint32_t id, const std::vector<std::wstring>& options, int selected) {
        auto& combo = Control<ComboBox>(id);
        const auto keep = combo.weak_from_this().lock();
        combo.SetItems(options);
        if (combo.GetSelectedIndex() != selected) combo.SetSelectedIndex(selected);
    }

    bool Form::Checked(uint32_t id) const {
        auto* widget = FindControl(id);
        if (!widget) return false;
        if (auto* radio = widget->As<RadioButton>()) return radio->IsChecked();
        if (auto* check = widget->As<CheckBox>()) return check->IsChecked();
        return false;
    }

    void Form::SetChecked(uint32_t id, bool checked) {
        auto* widget = FindControl(id);
        if (!widget) return;
        if (auto* radio = widget->As<RadioButton>())
            radio->SetChecked(checked);
        else if (auto* check = widget->As<CheckBox>())
            check->SetChecked(checked);
    }

    void Form::Click(uint32_t id) {
        auto* widget = FindControl(id);
        const auto keep = widget ? widget->weak_from_this().lock() : nullptr;
        if (!keep || !CanReceiveInput(widget)) return;
        keep->OnMouseDown(1, 1, VK_LBUTTON);
        if (!CanReceiveInput(widget)) return;
        keep->OnMouseUp(1, 1, VK_LBUTTON);
        ActivateWidget(widget);
    }

    Widget* Form::AddControl(const ControlSpec& spec) {
        auto widget = MakeWidget(spec.kind);
        if (!widget) return nullptr;
        widget->SetBounds(spec.bounds.X, spec.bounds.Y, spec.bounds.Width, spec.bounds.Height);
        if (!spec.caption.empty()) widget->SetCaption(std::wstring(spec.caption));
        widget->SetFont(std::wstring(spec.font), spec.fontSize, spec.fontStyle);
        widget->SetTextColor(spec.textColor);
        widget->SetGlowColor(spec.glowColor);
        widget->SetGlowScale(spec.glowScale);
        widget->SetVisible(spec.visible);
        widget->SetEnabled(spec.enabled);
        if (auto* label = widget->As<Label>()) label->SetAutoTextColor(spec.autoTextColor);
        if (auto* link = widget->As<Hyperlink>())
            link->SetColors(spec.textColor, 0xD20060C0, 0xD2800000);
        return &AddControl(spec.id, std::move(widget));
    }

    void Form::AddControls(std::span<const ControlSpec> specs) {
        for (const auto& spec : specs)
            AddControl(spec);
    }

    void Form::AddControls(std::span<const BasicControl> controls) {
        for (const auto& entry : controls) {
            ControlSpec spec{};
            spec.id = entry.id;
            spec.kind = entry.kind;
            AddControl(spec);
        }
    }

    Widget& Form::AddControl(uint32_t id, std::shared_ptr<Widget> widget) {
        auto notify = [this, id](int index) {
            if (!m_destroyed) OnSelection(id, index);
        };
        if (auto* combo = widget->As<ComboBox>()) combo->OnSelectionChanged = notify;
        if (auto* list = widget->As<ListView>()) {
            list->SetThemeColor(GetBaseColor());
            list->OnSelectionChanged = notify;
        }
        widget->SetId(id);
        m_controls.insert_or_assign(id, widget);
        return Add(std::move(widget));
    }

    void Form::MoveInto(Widget& parent, Widget* child) {
        const auto keep = child ? child->weak_from_this().lock() : nullptr;
        if (!keep || keep.get() == &parent) return;
        const POINT from = keep->GetWindowOrigin(), to = parent.GetWindowOrigin();
        keep->SetBounds(from.x - to.x, from.y - to.y, keep->GetWidth(), keep->GetHeight());
        parent.Add(keep);
    }

    void Form::MoveInto(uint32_t parent, std::initializer_list<uint32_t> ids) {
        if (auto* target = FindControl(parent)) MoveInto(*target, ids);
    }

    void Form::MoveInto(Widget& parent, std::initializer_list<uint32_t> ids) {
        for (const auto id : ids)
            MoveInto(parent, FindControl(id));
    }

    void Form::GroupRadios(std::initializer_list<uint32_t> ids) {
        auto& group = Add<Panel>(0, 0, GetWidth(), GetHeight());
        for (const auto id : ids)
            MoveInto(group, FindControl(id));
    }

    void Form::SetLayout(Layout layout, RECT margins) {
        m_layout = std::move(layout);
        m_layoutMargins = margins;
        ArrangeControls();
    }

    void Form::ArrangeControls() {
        if (m_layout) {
            m_layout->Apply({m_layoutMargins.left, m_layoutMargins.top,
                            GetWidth() - m_layoutMargins.left - m_layoutMargins.right,
                            GetHeight() - m_layoutMargins.top - m_layoutMargins.bottom});
        }
    }

    void Form::OnResized() {
        if (!m_destroyed) ArrangeControls();
    }

    LRESULT Form::HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_CREATE || msg == WM_DESTROY) m_destroyed = msg == WM_DESTROY;
        if (!m_destroyed && msg == WM_KEYDOWN && wp == VK_RETURN && m_defaultAction != 0) {
            if (HandleKey(msg, wp, lp)) return 0;
            Click(m_defaultAction);
            return 0;
        }
        LRESULT result = Window::HandleMessage(msg, wp, lp);
        if (!m_destroyed && msg == WM_DPICHANGED) ArrangeControls();
        return result;
    }

    void Form::Dispatch(Widget* widget) {
        if (!m_destroyed && widget && FindControl(widget->GetId()) == widget) OnAction(widget->GetId());
    }

} // namespace exui
