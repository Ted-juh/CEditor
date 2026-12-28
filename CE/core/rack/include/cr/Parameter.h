#pragma once
//
// Parameter.h — one parameter of a processor the rack hosts (what HoSTage's service reads, sets,
// automates and learns). Values are normalised 0..1, as a plug-in format gives them.

#include <string>
#include <vector>

namespace cr
{

class Parameter
{
public:
    virtual ~Parameter() = default;

    virtual float getValue() const = 0;
    virtual void setValue (float normalised) = 0;
    /** Sets the value and tells whoever hosts the processor (the worker, the DAW-like host side). */
    virtual void setValueNotifyingHost (float normalised) { setValue (normalised); }
    virtual float getDefaultValue() const { return 0.0f; }

    virtual void beginChangeGesture() {}
    virtual void endChangeGesture() {}

    virtual std::string getName (int maxLength) const = 0;
    virtual std::string getLabel() const { return {}; }
    /** The value as the processor writes it ("440 Hz"), for this normalised value. */
    virtual std::string getText (float normalised, int maxLength) const;
    virtual std::string getCurrentValueAsText() const { return getText (getValue(), 1024); }
    /** The processor's reading of typed text, normalised; the value itself when it cannot read it. */
    virtual float getValueForText (const std::string& text) const;

    virtual int getParameterIndex() const { return index; }
    virtual int getNumSteps() const { return 0; }
    virtual bool isDiscrete() const { return false; }
    virtual bool isBoolean() const { return false; }
    virtual bool isListening() const { return false; }

    int index = -1;
};

/** A processor that has parameters says so by deriving from this too. */
class ParameterOwner
{
public:
    virtual ~ParameterOwner() = default;
    virtual std::vector<Parameter*> getParameters() = 0;
};

inline std::string Parameter::getText (float normalised, int maxLength) const
{
    auto t = std::to_string (normalised);
    if (maxLength > 0 && static_cast<int> (t.size()) > maxLength) t.resize (static_cast<std::size_t> (maxLength));
    return t;
}

inline float Parameter::getValueForText (const std::string& text) const
{
    try { return std::stof (text); } catch (...) { return getValue(); }
}

} // namespace cr
