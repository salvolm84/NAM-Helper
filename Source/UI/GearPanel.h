#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "AppContext.h"
#include "Core/GearProfile.h"

/** One control of the gear's panel: knob, two-way switch or multi-position switch. */
class ControlCell : public juce::Component
{
public:
    static constexpr int kWidth = 112, kHeight = 138;

    ControlCell (GearProfile&, int index, std::function<void()> onValueChanged);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct SlideSwitch : public juce::Component
    {
        std::function<void()> onClick;
        bool on = false;
        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent& e) override { if (isEnabled() && contains (e.getPosition()) && onClick) onClick(); }
    };

    GearControl& control() { return profile.controls[(size_t) index]; }
    const GearControl& control() const { return profile.controls[(size_t) index]; }
    void syncFromControl();

    GearProfile& profile;
    const int index;
    std::function<void()> onValueChanged;

    juce::Slider knob;
    SlideSwitch slideSwitch;
    juce::OwnedArray<juce::TextButton> optionButtons;
    juce::ComboBox optionBox;
};

//==============================================================================
/** Modal editor for the list of controls (label, tag, type, range / options). */
class GearEditor : public juce::Component
{
public:
    explicit GearEditor (GearProfile&);
    ~GearEditor() override;

    std::function<void()> onChanged;
    std::function<void()> onClose;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    class Row;

    void rebuildRows();
    void rebuildRowsAsync();
    void addControl (GearControl::Type);
    void moveControl (int index, int delta);
    void deleteControl (int index);
    void changed();

    GearProfile& profile;
    juce::Viewport viewport;
    juce::Component rowsHolder;
    juce::OwnedArray<Row> rows;
    juce::TextButton addKnob { "+ KNOB" }, addSwitch { "+ SWITCH" }, addSelector { "+ MULTI-SWITCH" }, doneButton { "DONE" };
    juce::Rectangle<int> card, headerRow;
};

//==============================================================================
/** Brand / model, gear library actions and the live control panel. */
class GearCard : public juce::Component
{
public:
    GearCard (AppContext&, GearProfile&, GearLibrary&);

    std::function<void()> onProfileChanged;     // any change (values included)
    std::function<void()> onEditControls;

    void rebuildCells();
    void refreshLibrary();
    void restoreSession();
    void restoreSessionFrom (const GearProfile&);
    void setLocked (bool);
    bool isDirty() const;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void changed();
    void persistSession();
    void loadFile (const juce::File&);
    void newProfile();
    void saveProfile();
    void deleteProfile();
    void confirmDiscard (const juce::String& action, std::function<void()> then);
    void layoutGrid();

    AppContext& ctx;
    GearProfile& profile;
    GearLibrary& library;

    juce::File currentFile;
    GearProfile savedState;
    juce::Array<juce::File> libraryFiles;

    juce::ComboBox libraryBox;
    juce::TextButton newButton { "NEW" }, saveButton { "SAVE" }, deleteButton { "DELETE" }, editButton { "EDIT CONTROLS" };
    juce::TextEditor brandEditor, modelEditor;
    juce::Viewport viewport;
    juce::Component grid;
    juce::OwnedArray<ControlCell> cells;
    juce::ScopedMessageBox messageBox;
    juce::Rectangle<int> headerArea, fieldsArea;
};
