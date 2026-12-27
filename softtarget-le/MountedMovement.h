// SPDX-License-Identifier: AGPL-3.0-or-later
// Adapted from Horsepower's MountEnd swimming-state fix.
// See HORSEPOWER-NOTICE.md.
#pragma once

namespace MountedMovement
{
    using EventReceiver = UInt32 (__thiscall *)(void*, void*, void*);
    inline EventReceiver& OriginalReceiver()
    {
        static EventReceiver receiver = nullptr;
        return receiver;
    }
    inline const int*& EnabledFlag()
    {
        static const int* flag = nullptr;
        return flag;
    }
    inline const int*& ModEnabledFlag()
    {
        static const int* flag = nullptr;
        return flag;
    }
    inline UInt32 __fastcall Receive(void* self, void*, void* event, void* dispatcher)
    {
        // BSAnimationGraphEvent begins with its BSFixedString event tag.
        if(event && EnabledFlag() && *EnabledFlag() &&
           ModEnabledFlag() && *ModEnabledFlag())
        {
            const BSFixedString* tag = static_cast<const BSFixedString*>(event);
            if(tag->data && _stricmp(tag->data, "MountEnd") == 0)
            {
                PlayerCharacter* player = Engine::Player();
                if(player && (player->actorState.flags04 & ActorState::kState_Swimming))
                {
                    player->actorState.flags04 &= ~ActorState::kState_Swimming;
                    _MESSAGE("horse: cleared stale player swimming state at MountEnd");
                }
            }
        }
        return OriginalReceiver()(self, event, dispatcher);
    }
    inline bool Install(const int* enabled, const int* modEnabled)
    {
        if(OriginalReceiver()) return true;
        // Player animation event receiver slot on Skyrim LE 1.9.32.
        constexpr UInt32 slot = 0x010D2008;
        DWORD oldProtection = 0;
        if(!VirtualProtect(reinterpret_cast<void*>(slot), sizeof(void*),
                           PAGE_READWRITE, &oldProtection)) return false;
        EventReceiver previous = *reinterpret_cast<EventReceiver*>(slot);
        if(!previous)
        {
            DWORD ignored;
            VirtualProtect(reinterpret_cast<void*>(slot), sizeof(void*), oldProtection, &ignored);
            return false;
        }
        EnabledFlag() = enabled;
        ModEnabledFlag() = modEnabled;
        OriginalReceiver() = previous;
        *reinterpret_cast<void**>(slot) = reinterpret_cast<void*>(&Receive);
        DWORD ignored;
        VirtualProtect(reinterpret_cast<void*>(slot), sizeof(void*), oldProtection, &ignored);
        return true;
    }
}
