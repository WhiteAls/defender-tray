#ifndef DEFENDER_TRAY_VERSION_H
#define DEFENDER_TRAY_VERSION_H

#ifndef APP_VERSION_STR
#define APP_VERSION_STR "0.0.0-dev"
#endif

#ifndef APP_VER_MAJOR
#define APP_VER_MAJOR 0
#endif

#ifndef APP_VER_MINOR
#define APP_VER_MINOR 0
#endif

#ifndef APP_VER_PATCH
#define APP_VER_PATCH 0
#endif

#ifndef APP_VER_BUILD
#define APP_VER_BUILD 0
#endif

#define APP_WIDE2(x) L##x
#define APP_WIDE(x) APP_WIDE2(x)
#define APP_VERSION_WSTR APP_WIDE(APP_VERSION_STR)

#endif
