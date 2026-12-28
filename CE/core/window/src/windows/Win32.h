// What the Windows parts of cw share: text conversions, the module the code is in, DPI.

#pragma once

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
 #define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string>

namespace cw::win32
{

inline std::wstring wide (const std::string& text)
{
    if (text.empty())
        return {};
    const int size = MultiByteToWideChar (CP_UTF8, 0, text.data(), static_cast<int> (text.size()), nullptr, 0);
    std::wstring result (static_cast<std::size_t> (size), L'\0');
    MultiByteToWideChar (CP_UTF8, 0, text.data(), static_cast<int> (text.size()), result.data(), size);
    return result;
}

inline std::string narrow (const wchar_t* text)
{
    if (text == nullptr || *text == 0)
        return {};
    const int size = WideCharToMultiByte (CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    std::string result (static_cast<std::size_t> (size > 0 ? size - 1 : 0), '\0');
    WideCharToMultiByte (CP_UTF8, 0, text, -1, result.data(), size, nullptr, nullptr);
    return result;
}

// The module (program or plug-in DLL) this code was linked into: window classes are registered
// in its name, so two plug-ins with their own copies of cw never share one.
inline HINSTANCE thisModule()
{
    HMODULE module = nullptr;
    GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                        reinterpret_cast<LPCWSTR> (&thisModule), &module);
    return module;
}

// Pixels per logical unit (96 dpi) for a window, or for the system before there is one.
inline double scaleFor (HWND window)
{
    const UINT dpi = window != nullptr ? GetDpiForWindow (window) : GetDpiForSystem();
    return dpi > 0 ? dpi / 96.0 : 1.0;
}

inline int toPixels (int logical, double scale) { return static_cast<int> (logical * scale + (logical >= 0 ? 0.5 : -0.5)); }
inline int toLogical (int pixels, double scale) { return static_cast<int> (pixels / scale + (pixels >= 0 ? 0.5 : -0.5)); }

// Sent by a cw::AppWindow to its content when it has moved, so a web view can say so to WebView2.
inline UINT parentMovedMessage()
{
    static const UINT message = RegisterWindowMessageW (L"cw.parentMoved");
    return message;
}

} // namespace cw::win32
