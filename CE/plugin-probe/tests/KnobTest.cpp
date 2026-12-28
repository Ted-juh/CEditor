#include "Knob.h"
#include <iostream>
#include <limits>
#include <span>

#define CHECK(condition) do { if (!(condition)) { std::cerr << "Failed at line " << __LINE__ << ": " #condition "\n"; return 1; } } while (false)

int main()
{
    using probe::Knob;
    Knob first, second;
    CHECK (first.set (90));
    CHECK (second.set (11));
    const auto a = first.save();
    const auto b = second.save();
    CHECK (first.midi() == (Knob::Message { 0xb0, 74, 90 }));
    CHECK (second.midi() == (Knob::Message { 0xb0, 74, 11 }));

    Knob reopenedA, reopenedB;
    CHECK (reopenedB.restore (b));
    CHECK (reopenedA.restore (a));
    CHECK (reopenedA.value() == 90 && reopenedB.value() == 11);
    for (int i = 0; i <= 127; ++i)
    {
        CHECK (first.set (i));
        CHECK (second.restore (first.save()));
        CHECK (second.value() == i && second.midi()[2] == i);
    }
    const auto inFlight = reopenedA.snapshot();
    CHECK (reopenedA.restore (a)); // same value, different project generation
    CHECK (!reopenedA.applyEdit (inFlight, 27));
    CHECK (!reopenedA.set (std::numeric_limits<double>::quiet_NaN()));
    CHECK (!reopenedA.set (-1));
    CHECK (!reopenedA.set (128));
    for (size_t n = 0; n < a.size(); ++n)
        CHECK (!reopenedA.restore (std::span (a).first (n)));
    for (size_t i = 0; i < a.size(); ++i)
    {
        auto bad = a;
        bad[i] = 0xff;
        CHECK (!reopenedA.restore (bad));
    }
    CHECK (reopenedA.value() == 90);
}
