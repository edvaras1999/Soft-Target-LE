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
        std::vector<KhaosUI::Setting> settings[4][5];
        KhaosUI::Group groups[4][5] = {};
        KhaosUI::Tab tabs[4] = {};
        KhaosUI::Page page = {};
        volatile LONG pendingBind = 0;
        volatile LONG bindStarted = 0;
    };
    inline const char* GroupTitle(unsigned tab, unsigned group)
    {
        using KhaosHost::Tr;
        switch(tab * 5 + group)
        {
        case 0: return Tr("Profile", "Perfil", "Perfil");
        case 1: return Tr("Input bindings", "Controlos", "Controles");
        case 2: return Tr("Diagnostics", "Diagnostico", "Diagnostico");
        case 5: return Tr("Target selection", "Selecao de alvo", "Seleccion de objetivo");
        case 6: return Tr("Target switching", "Troca de alvo", "Cambio de objetivo");
        case 7: return Tr("Camera and aim", "Camara e mira", "Camara y punteria");
        case 8: return "SoftTarget";
        case 10: return "FreeCam";
        case 11: return "RaySense";
        case 12: return Tr("Beams", "Vigas", "Vigas");
        case 13: return Tr("Edges and obstacles", "Bordas e obstaculos", "Bordes y obstaculos");
        case 14: return Tr("Mounted / animation conditions", "Montada / condicoes de animacao", "Montura / condiciones de animacion");
        default: return Tr("Indicators", "Indicadores", "Indicadores");
        }
    }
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
    inline void Refresh();
    inline PageState& State()
    {
        static PageState state;
        static const bool initialized = [&]()
        {
            const auto& items = KhaosHost::Items();
            for(const auto& item : items)
            {
                if(item.tab < 0 || item.tab >= 4 || item.group < 0 || item.group >= 5) continue;
                const unsigned id = static_cast<unsigned>(state.entries.size());
                Entry* entry = new Entry(item);
                entry->bits = Bits(item.defV);
                state.entries.push_back(entry);
                const unsigned group = static_cast<unsigned>(item.group);
                KhaosUI::Setting setting = { id, item.label, KhaosUI::Check };
                if(item.kind == KhaosHost::kAction || item.kind == KhaosHost::kBind) setting.kind = KhaosUI::Action;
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
                state.settings[item.tab][group].push_back(setting);
            }
            for(unsigned tab = 0; tab < 4; ++tab)
            {
                unsigned count = 0;
                for(unsigned group = 0; group < 5; ++group)
                {
                    const auto& values = state.settings[tab][group];
                    if(values.empty()) continue;
                    state.groups[tab][count++] = {
                        GroupTitle(tab, group),
                        values.data(), static_cast<unsigned>(values.size()), group % 2
                    };
                }
                state.tabs[tab] = { KhaosHost::TabName(tab), state.groups[tab], count };
            }
            state.page = { 1, sizeof(KhaosUI::Page), "Dragonborn Unleashed",
                "0.4.1-dev", state.tabs, 4, Read, Write };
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
        if(item.kind == KhaosHost::kBind)
        {
            InterlockedExchange(&State().bindStarted, static_cast<LONG>(GetTickCount()));
            InterlockedExchange(&State().pendingBind, static_cast<LONG>(id + 1));
            return;
        }
        if(item.kind == KhaosHost::kToggle) value = value != 0 ? 1.0f : 0.0f;
        else if(item.kind != KhaosHost::kAction)
        {
            if(value < item.minV) value = item.minV;
            if(value > item.maxV) value = item.maxV;
        }
        InterlockedExchange(&entry->bits, Bits(value));
        InterlockedExchange(&entry->dirty, 1);
    }
    // The hosted settings API exposes actions rather than a key-binding widget.
    // Capture the next game input after the user closes the host menu.
    inline bool CaptureKey(unsigned device, unsigned code)
    {
        PageState& state = State();
        const LONG pending = InterlockedCompareExchange(&state.pendingBind, 0, 0);
        if(!pending) return false;
        const DWORD age = GetTickCount() - static_cast<DWORD>(InterlockedCompareExchange(&state.bindStarted, 0, 0));
        if(age > 10000) { InterlockedExchange(&state.pendingBind, 0); return false; }
        if(age < 400 || (device != kDeviceType_Keyboard && device != kDeviceType_Mouse)) return false;
        const unsigned id = static_cast<unsigned>(pending - 1);
        if(id >= state.entries.size()) { InterlockedExchange(&state.pendingBind, 0); return false; }
        const auto& item = state.entries[id]->item;
        if(device == kDeviceType_Mouse && (code > 4 ||
           (strcmp(item.key, "LockKey") && strcmp(item.key, "LockSwitchKey")))) return false;
        if(device == kDeviceType_Keyboard && code > 255) return false;
        InterlockedExchange(&state.pendingBind, 0);
        if(device == kDeviceType_Keyboard && code == 1) return true; // Escape cancels.
        const int value = device == kDeviceType_Mouse ? 256 + static_cast<int>(code) :
                          (code == 14 ? 0 : static_cast<int>(code));
        KhaosHost::WriteIniI(item.sec, item.key, value);
        LoadConfig();
        Refresh();
        _MESSAGE("KHA-OS: binding saved: %s = %d", item.key, value);
        return true;
    }
    inline void Refresh()
    {
        if(!g_iniPath[0]) return;
        PageState& state = State();
        const auto& items = KhaosHost::Items();
        unsigned offsets[4][5] = {};
        if(items.size() == state.entries.size())
        {
            for(unsigned i = 0; i < items.size(); ++i)
            {
                Entry* entry = state.entries[i];
                entry->item = items[i];
                const auto& item = entry->item;
                auto& setting = state.settings[item.tab][item.group][offsets[item.tab][item.group]++];
                setting.label = item.label;
                if(setting.kind == KhaosUI::Choice) setting.choices = item.choices;
            }
            for(unsigned tab = 0; tab < 4; ++tab)
            {
                state.tabs[tab].title = KhaosHost::TabName(tab);
                unsigned index = 0;
                for(unsigned group = 0; group < 5; ++group)
                    if(!state.settings[tab][group].empty())
                        state.groups[tab][index++].title = GroupTitle(tab, group);
            }
        }
        for(Entry* entry : state.entries)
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
