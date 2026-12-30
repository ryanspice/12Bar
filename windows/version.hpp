// The one place the version is written. app.rc and release.ps1 read it too.
#ifndef TB_MAJOR
#define TB_MAJOR 0
#endif
#ifndef TB_MINOR
#define TB_MINOR 1
#endif
#ifndef TB_PATCH
#define TB_PATCH 1
#endif
#define TB_TEXT_(x) #x
#define TB_TEXT(x) TB_TEXT_(x)
#define TB_VERSION TB_TEXT(TB_MAJOR) "." TB_TEXT(TB_MINOR) "." TB_TEXT(TB_PATCH)
