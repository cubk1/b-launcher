#pragma once

#include "Values.h"

#include <core/base/i18n.hpp>

#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

class FlagBinding final : public Flag {
public:
    std::function<bool()> getter;
    std::function<void(bool)> setter;

    FlagBinding(const std::string& owner, std::function<bool()> getter, std::function<void(bool)> setter);
    bool isOn() override;
    void flip() override;
};

class ModeBinding final : public Choice {
public:
    std::function<std::string()> getter;
    std::function<void(const std::string&)> setter;
    std::function<std::vector<std::string>()> source;
    std::function<std::string(const std::string&)> labeler;
    std::unordered_map<std::string, std::string> icons;
    std::unordered_map<std::string, uint32_t> images;
    std::unordered_map<std::string, float> imageRadii;
    bool anchors;

    ModeBinding(const std::string& owner, std::function<std::string()> getter,
                std::function<void(const std::string&)> setter, std::function<std::vector<std::string>()> source);

    // Own the mapping so a popup can retain the binding after its caller returns.
    // Unmapped values use the fallback label; unknown labels leave the value unchanged.
    template <class Value>
    static std::shared_ptr<ModeBinding> mapped(const std::string& owner, std::function<Value()> read,
                                                std::function<void(Value)> write,
                                                std::vector<std::pair<Value, std::string>> options,
                                                std::string fallback = {}) {
        auto mapping = std::make_shared<const std::vector<std::pair<Value, std::string>>>(std::move(options));
        std::function<std::string()> label;
        if (read) {
            label = [mapping, read = std::move(read), fallback = std::move(fallback)] {
                Value current = read();
                for (const auto& [value, text] : *mapping) {
                    if (value == current) return text;
                }
                return fallback;
            };
        }
        return std::make_shared<ModeBinding>(
                owner, std::move(label),
                [mapping, write = std::move(write)](const std::string& picked) {
                    if (!write) return;
                    for (const auto& [value, text] : *mapping) {
                        if (text == picked) {
                            write(value);
                            return;
                        }
                    }
                },
                [mapping] {
                    std::vector<std::string> labels;
                    labels.reserve(mapping->size());
                    for (const auto& [value, text] : *mapping) labels.push_back(text);
                    return labels;
                });
    }

    // Like mapped(), but each pair stores an i18n key resolved dynamically on every frame.
    template <class Value>
    static std::shared_ptr<ModeBinding> mappedTranslated(const std::string& owner, std::function<Value()> read,
                                                         std::function<void(Value)> write,
                                                         std::vector<std::pair<Value, std::string>> options,
                                                         std::string fallbackKey = {}) {
        auto binding = mapped<Value>(owner, std::move(read), std::move(write), std::move(options),
                                     std::move(fallbackKey));
        binding->labelWith([](const std::string& key) {
            return key.empty() ? std::string() : std::string(I18n::tr(key));
        });
        return binding;
    }

    std::vector<std::string> options() override;
    bool selected(const std::string& option) override;
    void choose(const std::string& option) override;
    std::string label() override;
    std::string optionLabel(const std::string& option) override;
    std::string optionIcon(const std::string& option) override;
    uint32_t optionImage(const std::string& option) override;
    float optionImageRadius(const std::string& option) override;
    bool anchorGlyphs() override;

    ModeBinding& labelWith(std::function<std::string(const std::string&)> fn);
    ModeBinding& icon(const std::string& option, int codepoint);
    ModeBinding& image(const std::string& option, uint32_t texture, float radius = 0.0f);
    ModeBinding& anchorIcons();
};

class NumberBinding final : public NumberValue {
public:
    std::function<double()> getter;
    std::function<void(double)> setter;
    double low;
    double high;
    double increment;
    std::string unit;
    bool translateUnit;

    NumberBinding(const std::string& owner, std::function<double()> getter, std::function<void(double)> setter,
                  double low, double high, double increment, const std::string& unit);
    double min() override;
    double max() override;
    double step() override;
    std::string suffix() override;
    double get() override;
    void set(double value) override;

    NumberBinding& unitKey(const std::string& key);
};

class ColorBinding final : public ColorValue {
public:
    std::function<uint32_t()> getter;
    std::function<void(uint32_t)> setter;
    bool hasDefault;
    uint32_t defaultColor;

    ColorBinding(const std::string& owner, std::function<uint32_t()> getter, std::function<void(uint32_t)> setter);
    uint32_t get() override;
    void set(uint32_t argb) override;
    bool resettable() override;
    void reset() override;

    ColorBinding& resetTo(uint32_t argb);
};

class TextBinding final : public TextValue {
public:
    std::function<std::string()> getter;
    std::function<void(const std::string&)> setter;
    std::string placeholder;
    bool translatePlaceholder;
    int limit;
    bool masked;

    TextBinding(const std::string& owner, std::function<std::string()> getter,
                std::function<void(const std::string&)> setter, const std::string& placeholder);
    std::string get() override;
    void set(const std::string& value) override;
    std::string hint() override;
    int maxLength() override;
    bool secret() override;

    TextBinding& hintKey(const std::string& key);
};
