/* Test shim: MinGW's <windows.h> leaves min/max out in C++; MSVC's defines them unless NOMINMAX.
   Put this directory first on the include path to see what MSVC sees. */
#include_next <windows.h>
#ifndef NOMINMAX
 #ifndef max
  #define max(a,b) (((a) > (b)) ? (a) : (b))
 #endif
 #ifndef min
  #define min(a,b) (((a) < (b)) ? (a) : (b))
 #endif
#endif
