// KHA-OS Nordic settings adapter. Include after the configuration implementation.
#pragma once
#include "KhaosIntegrator.h"
#include <vector>
#include <cstring>
#include <float.h>

namespace NordicSettings
{
    struct Entry
    {
        KhaosHost::MenuItem item;
        volatile LONG bits;
        volatile LONG dirty;
        explicit Entry(const KhaosHost::MenuItem& source) : item(source), bits(0), dirty(0) {}
    };
    // Entries are allocated once so the atomics and SDK pointers never move.
    struct PageState
    {
        std::vector<Entry*> entries;
        std::vector<KhaosUI::Setting> settings[6][2];
        KhaosUI::Group groups[6][2] = {};
        KhaosUI::Tab tabs[6] = {};
        KhaosUI::Page page = {};
    };
    inline LONG Bits(float value)
    {
        LONG bits;
        static_assert(sizeof(bits) == sizeof(value), "Win32 float size");
        memcpy(&bits, &value, sizeof(bits));
        return bits;
    }
    inline float Value(LONG bits)
    {
        float value;
        memcpy(&value, &bits, sizeof(value));
        return value;
    }
    inline float __cdecl Read(unsigned id);
    inline void __cdecl Write(unsigned id, float value);
    inline PageState& State()
    {
        static PageState state;
        static const bool initialized = [&]()
        {
            const auto& items = KhaosHost::Items();
            unsigned columns[6] = {};
            for(const auto& item : items)
            {
                if(item.tab < 0 || item.tab >= 6) continue;
                const unsigned id = static_cast<unsigned>(state.entries.size());
                Entry* entry = new Entry(item);
                entry->bits = Bits(item.defV);
                state.entries.push_back(entry);
                const unsigned column = columns[item.tab]++ % 2;
                KhaosUI::Setting setting = { id, item.label, KhaosUI::Check };
                if(item.kind == KhaosHost::kAction) setting.kind = KhaosUI::Action;
                else if(item.kind == KhaosHost::kChoice && item.choices && item.choiceCount > 0)
                {
                    setting.kind = KhaosUI::Choice;
                    setting.choices = item.choices;
                    setting.count = static_cast<unsigned>(item.choiceCount);
                }
                else if(item.kind != KhaosHost::kToggle)
                {
                    setting.kind = KhaosUI::Slider;
                    setting.minimum = item.minV;
                    setting.maximum = item.maxV;
                }
                state.settings[item.tab][column].push_back(setting);
            }
            for(unsigned tab = 0; tab < 6; ++tab)
            {
                unsigned count = 0;
                for(unsigned col = 0; col < 2; ++col)
                {
                    const auto& values = state.settings[tab][col];
                    if(values.empty()) continue;
                    state.groups[tab][count++] = {
                        col ? "Options continued" : "Options",
                        values.data(), static_cast<unsigned>(values.size()), col
                    };
                }
                state.tabs[tab] = { KhaosHost::TabName(tab), state.groups[tab], count };
            }
            state.page = { 1, sizeof(KhaosUI::Page), "Dragonborn Unleashed",
                "0.2.0-dev", state.tabs, 6, Read, Write };
            return true;
        }();
        (void)initialized;
        return state;
    }
    inline float __cdecl Read(unsigned id)
    {
        auto& entries = State().entries;
        if(id >= entries.size()) return 0;
        return Value(InterlockedCompareExchange(&entries[id]->bits, 0, 0));
    }
    inline void __cdecl Write(unsigned id, float value)
    {
        auto& entries = State().entries;
        if(id >= entries.size() || !_finite(value)) return;
        Entry* entry = entries[id];
        const auto& item = entry->item;
        if(item.kind == KhaosHost::kToggle) value = value != 0 ? 1.0f : 0.0f;
        else if(item.kind != KhaosHost::kAction)
        {
            if(value < item.minV) value = item.minV;
            if(value > item.maxV) value = item.maxV;
        }
        InterlockedExchange(&entry->bits, Bits(value));
        InterlockedExchange(&entry->dirty, 1);
    }
    inline void Refresh()
    {
        if(!g_iniPath[0]) return;
        for(Entry* entry : State().entries)
        {
            if(entry->item.kind == KhaosHost::kAction ||
               InterlockedCompareExchange(&entry->dirty, 0, 0)) continue;
            InterlockedExchange(&entry->bits, Bits(KhaosHost::ReadValue(entry->item)));
        }
    }
    // Called from the existing game input update, never from the host's drawing callbacks.
    inline void Flush()
    {
        if(!g_iniPath[0]) return;
        static DWORD last = 0;
        const DWORD now = GetTickCount();
        if(now - last < 350) return;
        last = now;
        bool changed = false;
        for(Entry* entry : State().entries)
        {
            if(!InterlockedExchange(&entry->dirty, 0)) continue;
            KhaosHost::WriteValue(entry->item,
                Value(InterlockedCompareExchange(&entry->bits, 0, 0)));
            changed = true;
        }
        if(changed)
        {
            LoadConfig();
            Refresh();
        }
    }
}
KHAOS_REGISTER_SETTINGS(NordicSettings::State().page)
