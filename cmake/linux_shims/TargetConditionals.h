/* Linux verification build only (never shipped): AEConfig.h selects the AE
** platform from __MACH__ + TargetConditionals.h. The Linux rig compiles the
** SDK headers in their macOS configuration (the closest match to our
** primary target) so every plugin TU can be compile/link-checked and driven
** by the mock host (tests/host). See cmake/AESdk.cmake. */
#pragma once
#define TARGET_OS_MAC 1
#define TARGET_OS_IPHONE 0
#define TARGET_OS_SIMULATOR 0
