/*
 * Force-included before every kernel source file.
 *
 * Some mingw-w64 DDK headers test NTDDI_* names that sdkddkver.h never
 * defines. An undefined name evaluates to 0 in #if, which silently
 * enables Vista+ declarations when building for XP. Define them here.
 */
#ifndef AXWIN_DDK_FIXUPS_H
#define AXWIN_DDK_FIXUPS_H

#define NTDDI_W2K      0x05000000
#define NTDDI_XP       0x05010000
#define NTDDI_WINVISTA 0x06000000
#define NTDDI_WIN7SP1  0x06010100

#endif
