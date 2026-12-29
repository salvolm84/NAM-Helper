#include "GearProfile.h"

#include <algorithm>
#include <cmath>

namespace
{
    juce::String typeKey (GearControl::Type t)
    {
        switch (t)
        {
            case GearControl::Type::knob:     return "knob";
            case GearControl::Type::toggle:   return "switch";
            case GearControl::Type::selector: return "multi_switch";
        }
        return "knob";
    }

    GearControl::Type typeFromKey (const juce::String& s)
    {
        if (s == "switch")       return GearControl::Type::toggle;
        if (s == "multi_switch") return GearControl::Type::selector;
        return GearControl::Type::knob;
    }

    juce::String collapseSpaces (const juce::String& s)
    {
        auto words = juce::StringArray::fromTokens (s, " \t", {});
        words.removeEmptyStrings();
        return words.joinIntoString (" ").trim();
    }
}

//==============================================================================
GearControl GearControl::makeKnob (const juce::String& label, const juce::String& tag,
                                   double min, double max, double step, double value)
{
    GearControl c;
    c.label = label;
    c.tag = tag;
    c.type = Type::knob;
    c.minValue = min;
    c.maxValue = max;
    c.step = step;
    c.value = value;
    c.sanitise();
    return c;
}

GearControl GearControl::makeToggle (const juce::String& label, const juce::String& tag,
                                     const juce::String& offName, const juce::String& onName)
{
    GearControl c;
    c.label = label;
    c.tag = tag;
    c.type = Type::toggle;
    c.options = { offName, onName };
    c.selected = 0;
    c.sanitise();
    return c;
}

GearControl GearControl::makeSelector (const juce::String& label, const juce::String& tag, const juce::StringArray& options)
{
    GearControl c;
    c.label = label;
    c.tag = tag;
    c.type = Type::selector;
    c.options = options;
    c.selected = 0;
    c.sanitise();
    return c;
}

juce::String GearControl::typeName (Type t)
{
    switch (t)
    {
        case Type::knob:     return "Knob";
        case Type::toggle:   return "Switch";
        case Type::selector: return "Multi-switch";
    }
    return "Knob";
}

juce::String GearControl::defaultTag (const juce::String& label)
{
    juce::String tag;
    for (auto& word : juce::StringArray::fromTokens (label, " -_/", {}))
        if (word.isNotEmpty())
            tag << word.substring (0, 1).toUpperCase();
    return tag;
}

void GearControl::sanitise()
{
    label = label.trim();
    tag = tag.trim().removeCharacters (" ");

    if (type == Type::knob)
    {
        if (! std::isfinite (minValue)) minValue = 0.0;
        if (! std::isfinite (maxValue)) maxValue = 10.0;
        if (maxValue <= minValue) maxValue = minValue + 1.0;
        if (! std::isfinite (step) || step < 0.0) step = 0.0;
        if (step > maxValue - minValue) step = maxValue - minValue;
        if (! std::isfinite (value)) value = minValue;
        value = snap (value);
    }
    else
    {
        juce::StringArray clean;
        for (auto& o : options)
            if (o.trim().isNotEmpty())
                clean.add (o.trim());

        if (type == Type::toggle)
        {
            while (clean.size() < 2)
                clean.add (clean.isEmpty() ? "Off" : "On");
            clean.removeRange (2, clean.size());
        }
        else
        {
            for (int i = clean.size(); i < 2; ++i)
                clean.add (juce::String (i + 1));
        }

        options = clean;
        selected = juce::jlimit (0, options.size() - 1, selected);
    }
}

void GearControl::setType (Type newType)
{
    if (newType == type)
        return;

    type = newType;

    switch (type)
    {
        case Type::knob:
            minValue = 0.0; maxValue = 10.0; step = 0.5; value = 5.0;
            break;
        case Type::toggle:
            options = { "Off", "On" };
            selected = 0;
            break;
        case Type::selector:
            options = { "1", "2", "3" };
            selected = 0;
            break;
    }
    sanitise();
}

double GearControl::snap (double v) const noexcept
{
    v = juce::jlimit (minValue, maxValue, v);

    if (step > 0.0)
    {
        v = minValue + std::round ((v - minValue) / step) * step;
        v = juce::jlimit (minValue, maxValue, v);
    }

    // Kill floating point noise so 0.1-steps print cleanly.
    const double scale = std::pow (10.0, decimalPlaces());
    return std::round (v * scale) / scale;
}

int GearControl::decimalPlaces() const noexcept
{
    if (step <= 0.0)
        return 2;

    for (int d = 0; d <= 3; ++d)
    {
        const double scaled = step * std::pow (10.0, d);
        if (std::abs (scaled - std::round (scaled)) < 1.0e-6)
            return d;
    }
    return 3;
}

juce::String GearControl::valueText() const
{
    if (type != Type::knob)
        return juce::isPositiveAndBelow (selected, options.size()) ? options[selected] : juce::String();

    auto s = juce::String (value, decimalPlaces());

    if (s.containsChar ('.'))
        s = s.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");

    if (s == "-0")
        s = "0";

    return s;
}

juce::String GearControl::fileToken() const
{
    if (! inFileName)
        return {};

    return (tag + valueText()).removeCharacters (" ");
}

juce::String GearControl::definitionText() const
{
    const auto dash = juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x93"));

    if (type == Type::knob)
    {
        auto fmt = [] (double v)
        {
            auto s = juce::String (v, 3);
            return s.containsChar ('.') ? s.trimCharactersAtEnd ("0").trimCharactersAtEnd (".") : s;
        };

        return "knob " + fmt (minValue) + dash + fmt (maxValue)
               + (step > 0.0 ? ", step " + fmt (step) : juce::String (", continuous"));
    }

    return (type == Type::toggle ? "switch: " : "multi-switch: ") + options.joinIntoString (" / ");
}

juce::var GearControl::toVar (bool includeValue) const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("label", label);
    o->setProperty ("tag", tag);
    o->setProperty ("type", typeKey (type));
    o->setProperty ("in_file_name", inFileName);

    if (type == Type::knob)
    {
        o->setProperty ("min", minValue);
        o->setProperty ("max", maxValue);
        o->setProperty ("step", step);
        if (includeValue) o->setProperty ("value", value);
    }
    else
    {
        juce::Array<juce::var> opts;
        for (auto& s : options) opts.add (s);
        o->setProperty ("options", opts);
        if (includeValue)
        {
            o->setProperty ("selected", selected);
            o->setProperty ("value", valueText());
        }
    }

    return juce::var (o);
}

GearControl GearControl::fromVar (const juce::var& v)
{
    GearControl c;

    if (auto* o = v.getDynamicObject())
    {
        c.label = o->getProperty ("label").toString();
        c.tag = o->getProperty ("tag").toString();
        c.type = typeFromKey (o->getProperty ("type").toString());
        c.inFileName = o->hasProperty ("in_file_name") ? (bool) o->getProperty ("in_file_name") : true;

        if (c.type == Type::knob)
        {
            c.minValue = o->hasProperty ("min") ? (double) o->getProperty ("min") : 0.0;
            c.maxValue = o->hasProperty ("max") ? (double) o->getProperty ("max") : 10.0;
            c.step = o->hasProperty ("step") ? (double) o->getProperty ("step") : 0.5;
            c.value = o->hasProperty ("value") ? (double) o->getProperty ("value") : c.minValue;
        }
        else
        {
            c.options.clear();
            if (auto* arr = o->getProperty ("options").getArray())
                for (auto& item : *arr)
                    c.options.add (item.toString());
            c.selected = (int) o->getProperty ("selected");
        }
    }

    c.sanitise();
    return c;
}

//==============================================================================
GearProfile GearProfile::makeDefault()
{
    GearProfile p;
    p.controls.push_back (GearControl::makeKnob ("Volume", "V"));
    p.controls.push_back (GearControl::makeKnob ("Tone", "T"));
    p.controls.push_back (GearControl::makeKnob ("Gain", "G"));
    return p;
}

bool GearProfile::hasName() const
{
    return brand.trim().isNotEmpty() || model.trim().isNotEmpty();
}

juce::String GearProfile::displayName() const
{
    const auto name = collapseSpaces (brand.trim() + " " + model.trim());
    return name.isNotEmpty() ? name : juce::String ("Untitled gear");
}

juce::String GearProfile::fileNameStem (const juce::String& extra) const
{
    if (! hasName())
        return {};

    juce::StringArray parts;
    parts.add (brand.trim());
    parts.add (model.trim());

    for (auto& c : controls)
        parts.add (c.fileToken());

    parts.add (extra.trim());

    auto stem = juce::File::createLegalFileName (collapseSpaces (parts.joinIntoString (" ")));

    // A trailing dot or space would confuse ".wav" handling.
    return stem.trimCharactersAtEnd (". ");
}

juce::var GearProfile::toVar (bool includeValues) const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("format", "nam-helper-gear");
    o->setProperty ("version", 1);
    o->setProperty ("brand", brand.trim());
    o->setProperty ("model", model.trim());

    juce::Array<juce::var> arr;
    for (auto& c : controls)
        arr.add (c.toVar (includeValues));
    o->setProperty ("controls", arr);

    return juce::var (o);
}

GearProfile GearProfile::fromVar (const juce::var& v)
{
    GearProfile p;

    if (auto* o = v.getDynamicObject())
    {
        p.brand = o->getProperty ("brand").toString();
        p.model = o->getProperty ("model").toString();

        if (auto* arr = o->getProperty ("controls").getArray())
            for (auto& item : *arr)
                p.controls.push_back (GearControl::fromVar (item));
    }

    return p;
}

juce::String GearProfile::toJson (bool includeValues) const
{
    return juce::JSON::toString (toVar (includeValues), false);
}

GearProfile GearProfile::fromJson (const juce::String& json)
{
    return fromVar (juce::JSON::parse (json));
}

bool GearProfile::sameDefinitionAs (const GearProfile& other) const
{
    return toJson (false) == other.toJson (false);
}

//==============================================================================
juce::String calibrationFileTokens (std::optional<double> sendDbu, std::optional<double> returnDbu)
{
    auto fmt = [] (double v)
    {
        v = std::round (v * 100.0) / 100.0;
        if (v == 0.0) v = 0.0;   // no "-0.00"
        return (v >= 0.0 ? "+" : "") + juce::String (v, 2);
    };

    juce::StringArray parts;
    if (sendDbu.has_value())   parts.add ("IN" + fmt (*sendDbu));
    if (returnDbu.has_value()) parts.add ("OUT" + fmt (*returnDbu));
    return parts.joinIntoString (" ");
}

//==============================================================================
GearLibrary::GearLibrary (juce::File f) : folder (std::move (f)) {}

juce::File GearLibrary::defaultFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("Application Support").getChildFile ("NAM Helper").getChildFile ("Gear Library");
}

juce::Array<juce::File> GearLibrary::list() const
{
    auto files = folder.findChildFiles (juce::File::findFiles, false, juce::String ("*") + kExtension);

    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
    {
        return a.getFileNameWithoutExtension().compareNatural (b.getFileNameWithoutExtension()) < 0;
    });

    return files;
}

juce::File GearLibrary::fileFor (const GearProfile& p) const
{
    auto name = juce::File::createLegalFileName (p.displayName()).trimCharactersAtEnd (". ");
    if (name.isEmpty())
        name = "Untitled gear";
    return folder.getChildFile (name + kExtension);
}

juce::Result GearLibrary::save (const GearProfile& p, juce::File& savedTo) const
{
    if (! p.hasName())
        return juce::Result::fail ("Enter a brand or model before saving.");

    if (auto r = folder.createDirectory(); r.failed())
        return juce::Result::fail ("Cannot create " + folder.getFullPathName() + ": " + r.getErrorMessage());

    savedTo = fileFor (p);

    if (! savedTo.replaceWithText (juce::JSON::toString (p.toVar (true), false)))
        return juce::Result::fail ("Cannot write " + savedTo.getFullPathName());

    return juce::Result::ok();
}

juce::Result GearLibrary::load (const juce::File& f, GearProfile& out) const
{
    auto v = juce::JSON::parse (f.loadFileAsString());

    if (v.getDynamicObject() == nullptr)
        return juce::Result::fail ("Not a gear profile: " + f.getFileName());

    out = GearProfile::fromVar (v);
    return juce::Result::ok();
}

bool GearLibrary::remove (const juce::File& f) const
{
    return f.isAChildOf (folder) && f.hasFileExtension (kExtension) && f.deleteFile();
}
