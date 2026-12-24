#pragma once
#include <windows.h>

// hw.dll / client.dll split is inferred from the values, not verified on your build.
namespace Offsets
{
    // client.dll
    const DWORD PlayerTeam    = 0x100DE4;
    const DWORD InMenu        = 0x135484;
    const DWORD view          = 0x12EAE0; // 0x12D9F0;
    const DWORD dwForceJump   = 0x131424;
    const DWORD dwForceDuck   = 0x1313A0;
    const DWORD dwForceAttack = 0x131360;
    const DWORD dwMaxFps      = 0x149B14;

    // hw.dll
    const DWORD fovscale1     = 0xEC9AA0;
    const DWORD fovscale2     = 0xEC9AB4;
    const DWORD recoil        = 0x122DFA4;
    const DWORD OnGround      = 0x122DF54;
    const DWORD WeaponID      = 0x108DA10;

    // hw.dll, player_info_t[32]
    const DWORD Name          = 0x0120439C;
    const DWORD Model         = 0x012043C8;
    const DWORD AnimState     = 0x01204418;
    const DWORD Posithion     = 0x01204420; // 0x01204360;
}
