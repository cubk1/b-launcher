#include "Bind.h"
#include "../panel/UiCommon.h"
#include "../panel/UiTheme.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include <algorithm>

std::string Choice::label() {
    std::vector<std::string> all = options();
    if (!multi()) {
        for (const std::string& option : all) {
            if (selected(option)) {
                return optionLabel(option);
            }
        }
        return std::string(I18n::tr("common.select"));
    }
    std::vector<std::string> picked;
    for (const std::string& option : all) {
        if (selected(option)) {
            picked.push_back(optionLabel(option));
        }
    }
    return picked.empty() ? std::string(I18n::tr("common.none"))
                          : b_launcher_base::join(picked, I18n::tr("common.list_separator"));
}

uint32_t Choice::optionColor(const std::string& option, bool selected) {
    (void) option;
    return selected ? UiTheme::textPrimary() : UiTheme::textMuted();
}

void NumberValue::nudge(double direction) {
    double stepValue = step();
    double amount = stepValue > 0 ? stepValue : (max() - min()) / 100.0;
    apply(get() + (direction > 0 ? amount : -amount));
}

void NumberValue::apply(double value) {
    double stepValue = step();
    if (stepValue > 0) {
        value = (double) Ui::roundl(value / stepValue) * stepValue;
    }
    set(std::max(min(), std::min(max(), value)));
}

FlagBinding::FlagBinding(const std::string& owner, std::function<bool()> getter, std::function<void(bool)> setter)
    : Flag(owner),
      getter(std::move(getter)),
      setter(std::move(setter)) {}

bool FlagBinding::isOn() {
    return getter ? getter() : false;
}

void FlagBinding::flip() {
    if (setter) {
        setter(!isOn());
    }
}

ModeBinding::ModeBinding(const std::string& owner, std::function<std::string()> getter,
                         std::function<void(const std::string&)> setter,
                         std::function<std::vector<std::string>()> source)
    : Choice(owner),
      getter(std::move(getter)),
      setter(std::move(setter)),
      source(std::move(source)),
      anchors(false) {}

std::vector<std::string> ModeBinding::options() {
    return source ? source() : std::vector<std::string>();
}

bool ModeBinding::selected(const std::string& option) {
    return getter && option == getter();
}

void ModeBinding::choose(const std::string& option) {
    if (setter) {
        setter(option);
    }
}

std::string ModeBinding::label() {
    return getter ? optionLabel(getter()) : std::string();
}

std::string ModeBinding::optionLabel(const std::string& option) {
    return labeler ? labeler(option) : option;
}

ModeBinding& ModeBinding::labelWith(std::function<std::string(const std::string&)> fn) {
    labeler = std::move(fn);
    return *this;
}

std::string ModeBinding::optionIcon(const std::string& option) {
    auto found = icons.find(option);
    return found == icons.end() ? std::string() : found->second;
}

uint32_t ModeBinding::optionImage(const std::string& option) {
    auto found = images.find(option);
    return found == images.end() ? 0u : found->second;
}

float ModeBinding::optionImageRadius(const std::string& option) {
    auto found = imageRadii.find(option);
    return found == imageRadii.end() ? 0.0f : found->second;
}

ModeBinding& ModeBinding::image(const std::string& option, uint32_t texture, float radius) {
    images[option] = texture;
    imageRadii[option] = radius;
    return *this;
}

bool ModeBinding::anchorGlyphs() {
    return anchors;
}

ModeBinding& ModeBinding::icon(const std::string& option, int codepoint) {
    icons[option] = Ui::glyph(codepoint);
    return *this;
}

ModeBinding& ModeBinding::anchorIcons() {
    anchors = true;
    return *this;
}

NumberBinding::NumberBinding(const std::string& owner, std::function<double()> getter,
                             std::function<void(double)> setter, double low, double high, double increment,
                             const std::string& unit)
    : NumberValue(owner),
      getter(std::move(getter)),
      setter(std::move(setter)),
      low(low),
      high(high),
      increment(increment),
      unit(unit),
      translateUnit(false) {}

double NumberBinding::min() {
    return low;
}

double NumberBinding::max() {
    return high;
}

double NumberBinding::step() {
    return increment;
}

std::string NumberBinding::suffix() {
    return translateUnit && !unit.empty() ? std::string(I18n::tr(unit)) : unit;
}

NumberBinding& NumberBinding::unitKey(const std::string& key) {
    unit = key;
    translateUnit = true;
    return *this;
}

double NumberBinding::get() {
    return getter ? getter() : 0.0;
}

void NumberBinding::set(double value) {
    if (setter) {
        setter(value);
    }
}

ColorBinding::ColorBinding(const std::string& owner, std::function<uint32_t()> getter,
                           std::function<void(uint32_t)> setter)
    : ColorValue(owner),
      getter(std::move(getter)),
      setter(std::move(setter)),
      hasDefault(false),
      defaultColor(0) {}

uint32_t ColorBinding::get() {
    return getter ? getter() : 0xFFFFFFFFu;
}

void ColorBinding::set(uint32_t argb) {
    if (setter) {
        setter(argb);
    }
}

bool ColorBinding::resettable() {
    return hasDefault;
}

void ColorBinding::reset() {
    if (hasDefault) {
        set(defaultColor);
    }
}

ColorBinding& ColorBinding::resetTo(uint32_t argb) {
    hasDefault = true;
    defaultColor = argb;
    return *this;
}

TextBinding::TextBinding(const std::string& owner, std::function<std::string()> getter,
                         std::function<void(const std::string&)> setter, const std::string& placeholder)
    : TextValue(owner),
      getter(std::move(getter)),
      setter(std::move(setter)),
      placeholder(placeholder),
      translatePlaceholder(false),
      limit(32),
      masked(false) {}

std::string TextBinding::get() {
    return getter ? getter() : std::string();
}

void TextBinding::set(const std::string& value) {
    if (setter) {
        setter(value);
    }
}

std::string TextBinding::hint() {
    return translatePlaceholder && !placeholder.empty() ? std::string(I18n::tr(placeholder)) : placeholder;
}

TextBinding& TextBinding::hintKey(const std::string& key) {
    placeholder = key;
    translatePlaceholder = true;
    return *this;
}

int TextBinding::maxLength() {
    return limit;
}

bool TextBinding::secret() {
    return masked;
}
