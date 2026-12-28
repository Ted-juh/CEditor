// Objective-C class names in cw's macOS code. Classes are one namespace for the whole process, so
// a plug-in build gives them a suffix of its own (CW_OBJC_SUFFIX, set by CE/plugin-probe): two of
// our plug-ins in one host never define the same class twice.

#pragma once

#ifndef CW_OBJC_SUFFIX
 #define CW_OBJC_SUFFIX
#endif
#define CW_JOIN_NAMES(a, b) a##b
#define CW_JOIN(a, b) CW_JOIN_NAMES (a, b)
#define CW_CLASS(name) CW_JOIN (name, CW_OBJC_SUFFIX)
