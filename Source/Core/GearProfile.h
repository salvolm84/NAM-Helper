#pragma once

#include <juce_core/juce_core.h>

#include <optional>
#include <vector>

/*
    A piece of gear (brand, model) and its control panel. Each control has a label,
    a short tag used in file names, a type and a current value:

        knob      continuous value between min and max (optional step)
        toggle    two-position switch, two state names (e.g. Off / On)
        selector  multi-position switch, N option names (e.g. Lo / Mid / Hi)

    The capture file name is  "<brand> <model> <tag><value> <tag><value> ... [extra]",
    e.g. "Boss BD2 V5 T4 G3".
*/
struct GearControl
{
    enum class Type { knob, toggle, selector };

    juce::String label;
    juce::String tag;                 // file name abbreviation; empty -> value only
    Type type = Type::knob;
    bool inFileName = true;

    // knob
    double minValue = 0.0, maxValue = 10.0, step = 0.5, value = 5.0;

    // toggle / selector
    juce::StringArray options;
    int selected = 0;

    static GearControl makeKnob (const juce::String& label, const juce::String& tag,
                                 double min = 0.0, double max = 10.0, double step = 0.5, double value = 5.0);
    static GearControl makeToggle (const juce::String& label, const juce::String& tag,
                                   const juce::String& offName = "Off", const juce::String& onName = "On");
    static GearControl makeSelector (const juce::String& label, const juce::String& tag, const juce::StringArray& options);

    static juce::String typeName (Type);
    static juce::String defaultTag (const juce::String& label);   // "Low Cut" -> "LC"

    /** Fixes inconsistent definitions (range, step, option count) and clamps the value. */
    void sanitise();

    /** Changes the type, giving sensible defaults for the new type. */
    void setType (Type);

    double snap (double v) const noexcept;
    int decimalPlaces() const noexcept;

    juce::String valueText() const;          // "5", "3.5", "On", "Hi"
    juce::String fileToken() const;          // "G3", "BOn"; empty if not in file name
    juce::String definitionText() const;     // "knob 0-10, step 0.5"

    juce::var toVar (bool includeValue = true) const;
    static GearControl fromVar (const juce::var&);
};

struct GearProfile
{
    juce::String brand, model;
    std::vector<GearControl> controls;

    static GearProfile makeDefault();        // Volume / Tone / Gain knobs

    juce::String displayName() const;        // "Boss BD2" (or "Untitled gear")
    bool hasName() const;

    /** "Boss BD2 V5 T4 G3 extra", made safe for a file name. Empty if no brand/model. */
    juce::String fileNameStem (const juce::String& extra = {}) const;

    juce::var toVar (bool includeValues = true) const;
    static GearProfile fromVar (const juce::var&);
    juce::String toJson (bool includeValues = true) const;
    static GearProfile fromJson (const juce::String&);

    /** Same brand, model and control definitions (values ignored). */
    bool sameDefinitionAs (const GearProfile& other) const;
};

/** File name tokens for the calibration, e.g. "IN+8.80 OUT+7.82".
    IN = Send Level (input_level_dbu), OUT = Return Level (output_level_dbu); a missing value is omitted. */
juce::String calibrationFileTokens (std::optional<double> sendDbu, std::optional<double> returnDbu);

/** Folder of saved gear profiles: one ".namgear" JSON file per gear. */
class GearLibrary
{
public:
    explicit GearLibrary (juce::File folder = defaultFolder());

    static juce::File defaultFolder();
    static constexpr const char* kExtension = ".namgear";

    juce::File getFolder() const { return folder; }

    juce::Array<juce::File> list() const;
    juce::File fileFor (const GearProfile&) const;
    juce::Result save (const GearProfile&, juce::File& savedTo) const;
    juce::Result load (const juce::File&, GearProfile&) const;
    bool remove (const juce::File&) const;

private:
    juce::File folder;
};
