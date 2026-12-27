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
        std::vector<KhaosUI::Setting> settings[7][2];
        KhaosUI::Group groups[7][2] = {};
        KhaosUI::Tab tabs[7] = {};
        KhaosUI::Page page = {};
        volatile LONG pendingBind = 0;
        volatile LONG bindStarted = 0;
    };
    inline unsigned GroupFor(const KhaosHost::MenuItem& item)
    {
        const char* k = item.key;
        switch(item.tab)
        {
        case 1: return !strncmp(k, "LockAuto", 8) || !strncmp(k, "LockFlick", 9) ||
                       !strncmp(k, "LockRangeWarn", 13) || !strcmp(k, "LockPriority");
        case 2: return !strncmp(k, "Bow", 3) || !strncmp(k, "LockBow", 7) ||
                       !strncmp(k, "NoSoftTargetBow", 15) || !strncmp(k, "LockArrow", 9);
        case 3: return !strncmp(k, "Edge", 4) || !strncmp(k, "Wall", 4) ||
                       !strncmp(k, "EnvJump", 7) || !strcmp(k, "ObstacleJumpBonus");
        case 5: return item.kind == KhaosHost::kBind && !strcmp(k, "MoveLearnKey");
        case 6: return item.kind == KhaosHost::kAction;
        default: return 0;
        }
    }
    inline const char* GroupTitle(unsigned tab, unsigned col)
    {
        static const char* titles[7][2] = {
            {"General", "Actions"}, {"Target selection", "Switching"},
            {"Camera and movement", "Bow camera"}, {"Beams and sensors", "Edges and obstacles"},
            {"Indicators", "Indicators"}, {"Key bindings", "Movement calibration"},
            {"Logging and hooks", "Maintenance"}
        };
        return titles[tab][col];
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
                if(item.tab < 0 || item.tab >= 7) continue;
                const unsigned id = static_cast<unsigned>(state.entries.size());
                Entry* entry = new Entry(item);
                entry->bits = Bits(item.defV);
                state.entries.push_back(entry);
                const unsigned column = GroupFor(item);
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
                state.settings[item.tab][column].push_back(setting);
            }
            for(unsigned tab = 0; tab < 7; ++tab)
            {
                unsigned count = 0;
                for(unsigned col = 0; col < 2; ++col)
                {
                    const auto& values = state.settings[tab][col];
                    if(values.empty()) continue;
                    state.groups[tab][count++] = {
                        GroupTitle(tab, col),
                        values.data(), static_cast<unsigned>(values.size()), col
                    };
                }
                state.tabs[tab] = { KhaosHost::TabName(tab), state.groups[tab], count };
            }
            state.page = { 1, sizeof(KhaosUI::Page), "Dragonborn Unleashed",
                "0.4.0-dev", state.tabs, 7, Read, Write };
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
