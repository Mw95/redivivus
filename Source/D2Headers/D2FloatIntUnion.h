// A float read back as its bits (the FPS overlay's and D2Sound's float to int moves). It lived in
// the Direct3D renderer's header, which both included for it; that renderer is gone.
#pragma once

#ifndef D2_DEFINED_D2FloatIntUnion
#define D2_DEFINED_D2FloatIntUnion
union D2FloatIntUnion {
    /* 0x00 */ float fValue;
    /* 0x00 */ int nValue;
};
#endif // D2_DEFINED_D2FloatIntUnion
