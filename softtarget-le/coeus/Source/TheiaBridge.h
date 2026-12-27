#pragma once

// Coeus <-> Theia camera-state ABI v1. Keep this POD-only: the two plugins
// are built independently and communicate only through C exports.
#define THEIA_BRIDGE_ABI_VERSION 1u

#define THEIA_AIM_NONE  0u
#define THEIA_AIM_BOW   1u
#define THEIA_AIM_MAGIC 2u

#pragma pack(push, 4)
struct TheiaExternalCameraState
{
    unsigned int abiVersion;
    unsigned int structSize;

    int          lockOnActive;
    unsigned int lockOnTargetFormId;

    int          weaponDrawnKnown;
    int          weaponDrawn;

    unsigned int aimKind;

    int          beastFormKnown;
    int          beastForm;
};
#pragma pack(pop)

typedef int  (__cdecl* THEIA_BridgeHandshakeFn)(unsigned int*);
typedef void (__cdecl* THEIA_PushStateFn)(const TheiaExternalCameraState*);

