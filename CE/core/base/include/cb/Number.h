// cb/Number.h — std::from_chars for a double, on every platform.
//
// The macOS C++ library has std::from_chars for whole numbers only: with a double it is declared
// deleted, in every Xcode up to the newest ones. There readDouble finds the number's end itself and
// has strtod_l read it in the C locale, which gives the same nearest double.
// Header only, and nothing but the standard library, so cv_value and the plug-in use it too.

#pragma once

#include <charconv>
#include <system_error>

#if ! defined (__cpp_lib_to_chars)
 #include <cmath>
 #include <cstdlib>
 #include <locale.h>
 #include <string>
 #if defined (__APPLE__)
  #include <xlocale.h>
 #endif
#endif

namespace cb
{

// As std::from_chars (first, last, value): no leading space or '+', `value` left alone unless the
// result says it was read, result_out_of_range past the largest double and for what rounds to 0.
// "inf" and "nan" are no numbers where strtod_l reads: no caller takes them.
inline std::from_chars_result readDouble (const char* first, const char* last, double& value)
{
   #if defined (__cpp_lib_to_chars)
    return std::from_chars (first, last, value);
   #else
    const auto digit = [last] (const char* p) { return p != last && *p >= '0' && *p <= '9'; };
    const char* p = first;
    if (p != last && *p == '-') ++p;
    bool any = false, zero = true;
    const auto digits = [&]
    {
        for (; digit (p); ++p) { any = true; if (*p != '0') zero = false; }
    };
    digits();
    if (p != last && *p == '.')
    {
        ++p;
        digits();
    }
    if (! any) return { first, std::errc::invalid_argument };
    if (p != last && (*p == 'e' || *p == 'E'))
    {
        const char* q = p + 1;
        if (q != last && (*q == '-' || *q == '+')) ++q;
        if (digit (q))
        {
            while (digit (q)) ++q;
            p = q;
        }
    }

    static const locale_t plain = newlocale (LC_ALL_MASK, "C", nullptr);
    const std::string text (first, p);
    const double read = strtod_l (text.c_str(), nullptr, plain);
    if (std::isinf (read) || (read == 0.0 && ! zero)) return { p, std::errc::result_out_of_range };
    value = read;
    return { p, std::errc() };
   #endif
}

} // namespace cb
