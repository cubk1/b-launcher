#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace UiGfx {

    // Maps opaque non-zero 32-bit handles to backend texture records.
    // Low 20 bits store 1-based slot index; high 12 bits store non-zero generation.
    template <typename T>
    class TextureTable {
    public:
        static constexpr uint32_t INDEX_MASK = 0x000FFFFFu;
        static constexpr uint32_t GEN_SHIFT = 20u;
        static constexpr uint32_t GEN_MASK = 0x0FFFu;

        uint32_t insert(T&& value) {
            uint32_t index = 0;
            if (!freeSlots.empty()) {
                index = freeSlots.back();
                freeSlots.pop_back();
            } else {
                if (slots.size() >= (size_t) INDEX_MASK - 1u) {
                    return 0;
                }
                index = (uint32_t) slots.size() + 1u;
                slots.push_back(Slot{});
            }
            Slot& slot = slots[(size_t) index - 1u];
            slot.value = std::move(value);
            slot.alive = true;
            if (slot.generation == 0) {
                slot.generation = 1u;
            }
            return (slot.generation << GEN_SHIFT) | index;
        }

        T* find(uint32_t handle) {
            Slot* slot = resolve(handle);
            return slot != nullptr ? &slot->value : nullptr;
        }

        const T* find(uint32_t handle) const {
            const Slot* slot = resolve(handle);
            return slot != nullptr ? &slot->value : nullptr;
        }

        bool erase(uint32_t handle, T* out = nullptr) {
            Slot* slot = resolve(handle);
            if (slot == nullptr) {
                return false;
            }
            if (out != nullptr) {
                *out = std::move(slot->value);
            } else {
                slot->value = T{};
            }
            slot->alive = false;
            slot->generation = (slot->generation + 1u) & GEN_MASK;
            if (slot->generation == 0) {
                slot->generation = 1u;
            }
            freeSlots.push_back(handle & INDEX_MASK);
            return true;
        }

        template <typename Fn>
        void forEach(Fn&& fn) {
            for (Slot& slot : slots) {
                if (slot.alive) {
                    fn(slot.value);
                }
            }
        }

        void clear() {
            slots.clear();
            freeSlots.clear();
        }

        size_t activeCount() const {
            return slots.size() - freeSlots.size();
        }

    private:
        struct Slot {
            T value{};
            uint32_t generation = 1u;
            bool alive = false;
        };

        Slot* resolve(uint32_t handle) {
            uint32_t index = handle & INDEX_MASK;
            uint32_t gen = (handle >> GEN_SHIFT) & GEN_MASK;
            if (index == 0 || gen == 0 || index > slots.size()) {
                return nullptr;
            }
            Slot& slot = slots[(size_t) index - 1u];
            return slot.alive && slot.generation == gen ? &slot : nullptr;
        }

        const Slot* resolve(uint32_t handle) const {
            uint32_t index = handle & INDEX_MASK;
            uint32_t gen = (handle >> GEN_SHIFT) & GEN_MASK;
            if (index == 0 || gen == 0 || index > slots.size()) {
                return nullptr;
            }
            const Slot& slot = slots[(size_t) index - 1u];
            return slot.alive && slot.generation == gen ? &slot : nullptr;
        }

        std::vector<Slot> slots;
        std::vector<uint32_t> freeSlots;
    };

} // namespace UiGfx
