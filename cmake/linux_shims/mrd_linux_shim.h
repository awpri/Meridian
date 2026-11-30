/* Linux verification build only (never shipped): the handful of Mac OS
** typedefs the AE SDK headers expect from CoreFoundation/MacTypes when
** compiled in their macOS configuration. Force-included (-include) into
** every TU that sees SDK headers on Linux. Only the NAMES matter — no
** Linux code ever passes these types to a real Apple API. */
#pragma once
#include <stdint.h>
typedef int32_t Fixed;                     /* MacTypes.h: 16.16 fixed */
typedef unsigned char Boolean;             /* MacTypes.h */
typedef char** Handle;                     /* MacTypes.h */
typedef const struct __CFURL* CFURLRef;    /* CFURL.h (opaque) */
/* SPFiles.h: pick the POSIX file-spec variant instead of Carbon FSRef. */
#define USE_POSIX_API 1
