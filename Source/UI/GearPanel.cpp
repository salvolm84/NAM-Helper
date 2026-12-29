#include "GearPanel.h"

#include "NamLookAndFeel.h"
#include "Theme.h"

using namespace juce;

namespace settingsKeysGear
{
    constexpr const char* currentGear     = "currentGear";
    constexpr const char* currentGearFile = "currentGearFile";
}

namespace
{
    void styleEditor (TextEditor& ed, const String& placeholder)
    {
        ed.setFont (theme::ui (14.0f));
        ed.setIndents (10, 0);
        ed.setTextToShowWhenEmpty (placeholder, theme::textFaint);
        ed.setSelectAllWhenFocused (true);
        ed.setJustification (Justification::centredLeft);
    }

    String trimNumber (double v)
    {
        auto s = String (v, 3);
        return s.containsChar ('.') ? s.trimCharactersAtEnd ("0").trimCharactersAtEnd (".") : s;
    }
}

//==============================================================================
// ControlCell
//==============================================================================
ControlCell::ControlCell (GearProfile& p, int i, std::function<void()> cb)
    : profile (p), index (i), onValueChanged (std::move (cb))
{
    auto& c = control();

    switch (c.type)
    {
        case GearControl::Type::knob:
        {
            knob.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
            knob.setRotaryParameters (MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
            knob.setRange (c.minValue, c.maxValue, c.step > 0.0 ? c.step : 0.0);
            knob.setTextBoxStyle (Slider::TextBoxBelow, false, 74, 22);
            knob.setColour (Slider::textBoxTextColourId, theme::text);
            knob.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
            knob.setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
            knob.setColour (Slider::textBoxHighlightColourId, theme::accent.withAlpha (0.3f));
            knob.setMouseDragSensitivity (220);
            knob.setVelocityBasedMode (false);
            knob.setDoubleClickReturnValue (true, c.snap ((c.minValue + c.maxValue) * 0.5));
            knob.textFromValueFunction = [this] (double v)
            {
                auto tmp = control();
                tmp.value = tmp.snap (v);
                return tmp.valueText();
            };
            knob.valueFromTextFunction = [] (const String& s) { return s.getDoubleValue(); };
            knob.setValue (c.value, dontSendNotification);
            knob.onValueChange = [this]
            {
                auto& ctl = control();
                const double v = ctl.snap (knob.getValue());
                if (std::abs (v - ctl.value) > 1.0e-9)
                {
                    ctl.value = v;
                    if (onValueChanged) onValueChanged();
                }
            };
            knob.setTooltip (c.label + ": drag, scroll or type a value. Double-click resets to the middle.");
            addAndMakeVisible (knob);
            break;
        }

        case GearControl::Type::toggle:
            slideSwitch.onClick = [this]
            {
                control().selected = control().selected == 0 ? 1 : 0;
                syncFromControl();
                if (onValueChanged) onValueChanged();
            };
            addAndMakeVisible (slideSwitch);
            break;

        case GearControl::Type::selector:
            if (c.options.size() <= 4)
            {
                for (int o = 0; o < c.options.size(); ++o)
                {
                    auto* b = optionButtons.add (new TextButton (c.options[o]));
                    NamLookAndFeel::setVariant (*b, "seg");
                    b->setRadioGroupId (4242);
                    b->setClickingTogglesState (false);
                    b->onClick = [this, o]
                    {
                        control().selected = o;
                        syncFromControl();
                        if (onValueChanged) onValueChanged();
                    };
                    addAndMakeVisible (b);
                }
            }
            else
            {
                for (int o = 0; o < c.options.size(); ++o)
                    optionBox.addItem (c.options[o], o + 1);
                optionBox.onChange = [this]
                {
                    control().selected = jmax (0, optionBox.getSelectedId() - 1);
                    if (onValueChanged) onValueChanged();
                    repaint();
                };
                addAndMakeVisible (optionBox);
            }
            break;
    }

    syncFromControl();
}

void ControlCell::syncFromControl()
{
    const auto& c = control();
    slideSwitch.on = c.selected == 1;
    slideSwitch.repaint();

    for (int o = 0; o < optionButtons.size(); ++o)
        optionButtons[o]->setToggleState (o == c.selected, dontSendNotification);

    optionBox.setSelectedId (c.selected + 1, dontSendNotification);
    repaint();
}

void ControlCell::resized()
{
    auto r = getLocalBounds().reduced (8);
    r.removeFromTop (20);   // label

    switch (control().type)
    {
        case GearControl::Type::knob:
            knob.setBounds (r);
            break;
        case GearControl::Type::toggle:
            slideSwitch.setBounds (r.withTrimmedBottom (22));
            break;
        case GearControl::Type::selector:
        {
            if (optionButtons.isEmpty())
            {
                optionBox.setBounds (r.withSizeKeepingCentre (r.getWidth(), 30).translated (0, -10));
                break;
            }

            auto area = r.withTrimmedBottom (2);
            const int n = optionButtons.size();
            const int h = jmin (24, (area.getHeight() - (n - 1) * 3) / n);
            auto stack = area.withSizeKeepingCentre (area.getWidth() - 8, n * h + (n - 1) * 3);
            for (auto* b : optionButtons)
            {
                b->setBounds (stack.removeFromTop (h));
                stack.removeFromTop (3);
            }
            break;
        }
    }
}

void ControlCell::paint (Graphics& g)
{
    const auto& c = control();
    auto r = getLocalBounds().toFloat();
    theme::fillPanel (g, r, 10.0f, theme::panelRaised.withAlpha (0.55f), theme::border);

    auto top = r.reduced (8.0f).removeFromTop (18.0f);
    g.setColour (theme::text);
    g.setFont (theme::caption (10.5f));
    g.drawText (c.label.toUpperCase(), top, Justification::centred, true);

    if (c.inFileName && c.tag.isNotEmpty())
    {
        g.setColour (theme::textFaint);
        g.setFont (theme::mono (9.5f));
        g.drawText (c.tag, r.reduced (6.0f).removeFromTop (12.0f), Justification::topRight, false);
    }

    if (c.type == GearControl::Type::toggle || (c.type == GearControl::Type::selector && ! optionBox.isVisible()))
    {
        if (c.type == GearControl::Type::toggle)
        {
            auto bottom = r.reduced (8.0f).removeFromBottom (22.0f);
            g.setFont (theme::mono (13.0f, true));
            g.setColour (c.selected == 1 ? theme::accent : theme::textDim);
            g.drawText (c.valueText(), bottom, Justification::centred, true);
        }
    }
    else if (c.type == GearControl::Type::selector)
    {
        auto bottom = r.reduced (8.0f).removeFromBottom (24.0f);
        g.setFont (theme::mono (13.0f, true));
        g.setColour (theme::accent);
        g.drawText (c.valueText(), bottom, Justification::centred, true);
    }
}

void ControlCell::SlideSwitch::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    auto track = r.withSizeKeepingCentre (30.0f, jmin (60.0f, r.getHeight() - 8.0f));

    g.setColour (on ? theme::accent.withAlpha (0.22f) : theme::well);
    g.fillRoundedRectangle (track, 15.0f);
    g.setColour (on ? theme::accent : theme::borderHi);
    g.drawRoundedRectangle (track.reduced (0.5f), 15.0f, 1.2f);

    auto knobR = Rectangle<float> (22.0f, 22.0f).withCentre ({ track.getCentreX(), on ? track.getY() + 15.0f : track.getBottom() - 15.0f });
    g.setColour (on ? theme::accent : theme::textDim);
    g.fillEllipse (knobR);
    g.setColour (theme::bg.withAlpha (0.35f));
    g.fillRect (knobR.withSizeKeepingCentre (10.0f, 1.5f));
}

//==============================================================================
// GearEditor
//==============================================================================
class GearEditor::Row : public Component
{
public:
    Row (GearEditor& o, int i) : owner (o), index (i)
    {
        auto& c = ctl();

        styleEditor (labelEd, "Label");
        labelEd.setText (c.label, dontSendNotification);
        labelEd.onTextChange = [this]
        {
            auto& cc = ctl();
            const bool autoTag = cc.tag.isEmpty() || cc.tag == GearControl::defaultTag (cc.label);
            cc.label = labelEd.getText();
            if (autoTag)
            {
                cc.tag = GearControl::defaultTag (cc.label);
                tagEd.setText (cc.tag, dontSendNotification);
            }
            owner.changed();
        };
        addAndMakeVisible (labelEd);

        styleEditor (tagEd, "Tag");
        tagEd.setInputRestrictions (8, {});
        tagEd.setText (c.tag, dontSendNotification);
        tagEd.setTooltip ("Short name used in the file name, e.g. G for Gain -> G3");
        tagEd.onTextChange = [this] { ctl().tag = tagEd.getText().removeCharacters (" "); owner.changed(); };
        addAndMakeVisible (tagEd);

        typeBox.addItem ("Knob", 1);
        typeBox.addItem ("Switch", 2);
        typeBox.addItem ("Multi-switch", 3);
        typeBox.setSelectedId ((int) c.type + 1, dontSendNotification);
        typeBox.onChange = [this]
        {
            ctl().setType ((GearControl::Type) (typeBox.getSelectedId() - 1));
            owner.changed();
            owner.rebuildRowsAsync();
        };
        addAndMakeVisible (typeBox);

        for (auto* ed : { &p1, &p2, &p3 })
        {
            styleEditor (*ed, {});
            ed->onReturnKey = [this] { applyParams(); };
            ed->onFocusLost = [this] { applyParams(); };
            addChildComponent (*ed);
        }

        inName.setTooltip ("Include this control in the file name");
        inName.setToggleState (c.inFileName, dontSendNotification);
        inName.onClick = [this] { ctl().inFileName = inName.getToggleState(); owner.changed(); };
        addAndMakeVisible (inName);

        for (auto* b : { &upButton, &downButton, &deleteButton })
        {
            NamLookAndFeel::setVariant (*b, "ghost");
            addAndMakeVisible (*b);
        }
        upButton.setTooltip ("Move up");
        downButton.setTooltip ("Move down");
        deleteButton.setTooltip ("Remove control");
        upButton.onClick = [this] { owner.moveControl (index, -1); };
        downButton.onClick = [this] { owner.moveControl (index, +1); };
        deleteButton.onClick = [this] { owner.deleteControl (index); };

        upButton.setEnabled (index > 0);
        downButton.setEnabled (index < (int) owner.profile.controls.size() - 1);

        showParams();
    }

    void showParams()
    {
        const auto& c = ctl();

        if (c.type == GearControl::Type::knob)
        {
            p1.setTextToShowWhenEmpty ("Min", theme::textFaint);
            p2.setTextToShowWhenEmpty ("Max", theme::textFaint);
            p3.setTextToShowWhenEmpty ("Step (0 = free)", theme::textFaint);
            p1.setText (trimNumber (c.minValue), dontSendNotification);
            p2.setText (trimNumber (c.maxValue), dontSendNotification);
            p3.setText (trimNumber (c.step), dontSendNotification);
            p1.setTooltip ("Minimum");
            p2.setTooltip ("Maximum");
            p3.setTooltip ("Step size (0 = continuous)");
            p1.setVisible (true); p2.setVisible (true); p3.setVisible (true);
        }
        else if (c.type == GearControl::Type::toggle)
        {
            p1.setTextToShowWhenEmpty ("Off state", theme::textFaint);
            p2.setTextToShowWhenEmpty ("On state", theme::textFaint);
            p1.setText (c.options[0], dontSendNotification);
            p2.setText (c.options[1], dontSendNotification);
            p1.setTooltip ("Name of the first (down / off) position");
            p2.setTooltip ("Name of the second (up / on) position");
            p1.setVisible (true); p2.setVisible (true); p3.setVisible (false);
        }
        else
        {
            p1.setTextToShowWhenEmpty ("Options, comma separated: Lo, Mid, Hi", theme::textFaint);
            p1.setText (c.options.joinIntoString (", "), dontSendNotification);
            p1.setTooltip ("Positions of the switch, separated by commas");
            p1.setVisible (true); p2.setVisible (false); p3.setVisible (false);
        }
        resized();
    }

    void applyParams()
    {
        auto& c = ctl();

        if (c.type == GearControl::Type::knob)
        {
            c.minValue = p1.getText().getDoubleValue();
            c.maxValue = p2.getText().getDoubleValue();
            c.step = p3.getText().getDoubleValue();
        }
        else if (c.type == GearControl::Type::toggle)
        {
            c.options = { p1.getText(), p2.getText() };
        }
        else
        {
            c.options = StringArray::fromTokens (p1.getText(), ",", {});
            c.options.trim();
        }

        c.sanitise();
        showParams();   // show the sanitised definition
        owner.changed();
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (0, 5);
        const int gap = 8;

        deleteButton.setBounds (r.removeFromRight (34)); r.removeFromRight (4);
        downButton.setBounds (r.removeFromRight (34));   r.removeFromRight (4);
        upButton.setBounds (r.removeFromRight (34));     r.removeFromRight (gap);
        inName.setBounds (r.removeFromRight (44));       r.removeFromRight (gap);

        labelEd.setBounds (r.removeFromLeft (180)); r.removeFromLeft (gap);
        tagEd.setBounds (r.removeFromLeft (64));    r.removeFromLeft (gap);
        typeBox.setBounds (r.removeFromLeft (140)); r.removeFromLeft (gap);

        const auto& c = ctl();
        if (c.type == GearControl::Type::knob)
        {
            const int w = (r.getWidth() - 2 * gap) / 3;
            p1.setBounds (r.removeFromLeft (w)); r.removeFromLeft (gap);
            p2.setBounds (r.removeFromLeft (w)); r.removeFromLeft (gap);
            p3.setBounds (r);
        }
        else if (c.type == GearControl::Type::toggle)
        {
            const int w = (r.getWidth() - gap) / 2;
            p1.setBounds (r.removeFromLeft (w)); r.removeFromLeft (gap);
            p2.setBounds (r);
        }
        else
        {
            p1.setBounds (r);
        }
    }

    void paint (Graphics& g) override
    {
        g.setColour (theme::border);
        g.fillRect (getLocalBounds().removeFromBottom (1));
    }

    void paintOverChildren (Graphics& g) override
    {
        auto glyph = [&g] (Component& b, int kind)
        {
            auto c = b.getBounds().toFloat().getCentre();
            if (kind < 2)
            {
                Path p;
                if (kind == 0) p.addTriangle (c.x - 5, c.y + 3, c.x + 5, c.y + 3, c.x, c.y - 4);
                else           p.addTriangle (c.x - 5, c.y - 3, c.x + 5, c.y - 3, c.x, c.y + 4);
                g.setColour (b.isEnabled() ? theme::textDim : theme::textFaint.withAlpha (0.4f));
                g.fillPath (p);
            }
            else
            {
                g.setColour (theme::danger.withAlpha (0.9f));
                g.drawLine (c.x - 4.5f, c.y - 4.5f, c.x + 4.5f, c.y + 4.5f, 1.6f);
                g.drawLine (c.x - 4.5f, c.y + 4.5f, c.x + 4.5f, c.y - 4.5f, 1.6f);
            }
        };

        glyph (upButton, 0);
        glyph (downButton, 1);
        glyph (deleteButton, 2);

        // Inline hints so the range fields stay readable once filled in
        const auto& c = owner.profile.controls[(size_t) index];
        auto hint = [&g] (TextEditor& ed, const String& text)
        {
            if (! ed.isVisible()) return;
            g.setColour (theme::textFaint);
            g.setFont (theme::caption (9.5f));
            g.drawText (text.toUpperCase(), ed.getBounds().toFloat().reduced (10.0f, 0), Justification::centredRight, false);
        };

        if (c.type == GearControl::Type::knob)        { hint (p1, "min"); hint (p2, "max"); hint (p3, "step"); }
        else if (c.type == GearControl::Type::toggle) { hint (p1, "pos 1"); hint (p2, "pos 2"); }
    }

private:
    GearControl& ctl() { return owner.profile.controls[(size_t) index]; }

    GearEditor& owner;
    const int index;
    TextEditor labelEd, tagEd, p1, p2, p3;
    ComboBox typeBox;
    ToggleButton inName;
    TextButton upButton, downButton, deleteButton;
};

GearEditor::GearEditor (GearProfile& p) : profile (p)
{
    setWantsKeyboardFocus (true);

    viewport.setViewedComponent (&rowsHolder, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (8);
    addAndMakeVisible (viewport);

    for (auto* b : { &addKnob, &addSwitch, &addSelector })
    {
        NamLookAndFeel::setVariant (*b, "ghost");
        addAndMakeVisible (*b);
    }
    addKnob.onClick = [this] { addControl (GearControl::Type::knob); };
    addSwitch.onClick = [this] { addControl (GearControl::Type::toggle); };
    addSelector.onClick = [this] { addControl (GearControl::Type::selector); };

    NamLookAndFeel::setVariant (doneButton, "primary");
    doneButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible (doneButton);

    rebuildRows();
}

GearEditor::~GearEditor() = default;

void GearEditor::changed()
{
    if (onChanged) onChanged();
}

void GearEditor::rebuildRows()
{
    rows.clear();

    for (int i = 0; i < (int) profile.controls.size(); ++i)
        rowsHolder.addAndMakeVisible (rows.add (new Row (*this, i)));

    resized();
}

void GearEditor::rebuildRowsAsync()
{
    MessageManager::callAsync ([safe = Component::SafePointer<GearEditor> (this)]
    {
        if (safe != nullptr) safe->rebuildRows();
    });
}

void GearEditor::addControl (GearControl::Type type)
{
    const int n = (int) profile.controls.size() + 1;

    switch (type)
    {
        case GearControl::Type::knob:     profile.controls.push_back (GearControl::makeKnob ("Knob " + String (n), "K" + String (n))); break;
        case GearControl::Type::toggle:   profile.controls.push_back (GearControl::makeToggle ("Switch " + String (n), "S" + String (n))); break;
        case GearControl::Type::selector: profile.controls.push_back (GearControl::makeSelector ("Mode", "M", { "1", "2", "3" })); break;
    }

    changed();
    rebuildRows();
    viewport.setViewPosition (0, jmax (0, rowsHolder.getHeight() - viewport.getHeight()));

    if (! rows.isEmpty())
        MessageManager::callAsync ([safe = Component::SafePointer<GearEditor> (this)]
        {
            if (safe != nullptr && ! safe->rows.isEmpty())
                if (auto* ed = dynamic_cast<TextEditor*> (safe->rows.getLast()->getChildComponent (0)))
                    ed->grabKeyboardFocus();
        });
}

void GearEditor::moveControl (int index, int delta)
{
    const int target = index + delta;
    if (! isPositiveAndBelow (target, (int) profile.controls.size()))
        return;

    std::swap (profile.controls[(size_t) index], profile.controls[(size_t) target]);
    changed();
    rebuildRowsAsync();
}

void GearEditor::deleteControl (int index)
{
    if (! isPositiveAndBelow (index, (int) profile.controls.size()))
        return;

    profile.controls.erase (profile.controls.begin() + index);
    changed();
    rebuildRowsAsync();
}

void GearEditor::resized()
{
    card = getLocalBounds().withSizeKeepingCentre (jmin (getWidth() - 40, 1040), jmin (getHeight() - 40, 640));
    auto r = card.reduced (26);
    r.removeFromTop (54);
    headerRow = r.removeFromTop (20);
    r.removeFromTop (4);

    auto bottom = r.removeFromBottom (38);
    r.removeFromBottom (14);
    doneButton.setBounds (bottom.removeFromRight (110));
    addKnob.setBounds (bottom.removeFromLeft (100));       bottom.removeFromLeft (8);
    addSwitch.setBounds (bottom.removeFromLeft (110));     bottom.removeFromLeft (8);
    addSelector.setBounds (bottom.removeFromLeft (150));

    viewport.setBounds (r);
    const int rowH = 52;
    const int w = r.getWidth() - (rows.size() * rowH > r.getHeight() ? 12 : 0);
    rowsHolder.setSize (w, jmax (r.getHeight(), rows.size() * rowH));
    for (int i = 0; i < rows.size(); ++i)
        rows[i]->setBounds (0, i * rowH, w, rowH);
}

void GearEditor::paint (Graphics& g)
{
    g.fillAll (Colours::black.withAlpha (0.62f));
    theme::fillPanel (g, card.toFloat(), 14.0f, theme::panel, theme::borderHi);

    auto r = card.toFloat().reduced (26.0f);
    g.setColour (theme::text);
    g.setFont (theme::ui (18.0f, true));
    g.drawText ("Control panel  " + String (CharPointer_UTF8 ("\xc2\xb7")) + "  " + profile.displayName(),
                r.removeFromTop (26.0f), Justification::centredLeft, true);
    g.setColour (theme::textFaint);
    g.setFont (theme::ui (12.0f));
    g.drawText ("The file name is built from Brand, Model, then each control's tag + value in this order. "
                "Untick the switch to keep a control out of the file name.",
                r.removeFromTop (18.0f), Justification::centredLeft, true);

    // Column captions (match Row::resized)
    auto h = headerRow.toFloat();
    const float gap = 8.0f;
    auto right = h;
    right.removeFromRight (34 + 4 + 34 + 4 + 34 + gap);
    auto inNameCap = right.removeFromRight (44);
    right.removeFromRight (gap);
    auto labelCap = right.removeFromLeft (180); right.removeFromLeft (gap);
    auto tagCap = right.removeFromLeft (64);    right.removeFromLeft (gap);
    auto typeCap = right.removeFromLeft (140);  right.removeFromLeft (gap);

    theme::drawCaption (g, "Label", labelCap, theme::textFaint);
    theme::drawCaption (g, "Tag", tagCap, theme::textFaint);
    theme::drawCaption (g, "Type", typeCap, theme::textFaint);
    theme::drawCaption (g, "Range / positions", right, theme::textFaint);
    theme::drawCaption (g, "Name", inNameCap, theme::textFaint);

    if (rows.isEmpty())
    {
        g.setColour (theme::textDim);
        g.setFont (theme::ui (13.0f));
        g.drawText ("No controls yet: add knobs and switches below.", viewport.getBounds().toFloat(), Justification::centred, false);
    }
}

void GearEditor::mouseDown (const MouseEvent& e)
{
    if (! card.contains (e.getPosition()) && onClose)
        onClose();
}

bool GearEditor::keyPressed (const KeyPress& key)
{
    if (key == KeyPress::escapeKey && onClose)
    {
        onClose();
        return true;
    }
    return false;
}

//==============================================================================
// GearCard
//==============================================================================
GearCard::GearCard (AppContext& c, GearProfile& p, GearLibrary& l) : ctx (c), profile (p), library (l)
{
    libraryBox.setTextWhenNothingSelected ("Gear library...");
    libraryBox.setTextWhenNoChoicesAvailable ("Library is empty");
    libraryBox.onChange = [this]
    {
        const int idx = libraryBox.getSelectedId() - 1;
        if (! isPositiveAndBelow (idx, libraryFiles.size()))
            return;

        const auto file = libraryFiles[idx];
        if (file == currentFile)
            return;

        confirmDiscard ("open " + file.getFileNameWithoutExtension(), [this, file] { loadFile (file); });
    };
    addAndMakeVisible (libraryBox);

    for (auto* b : { &newButton, &saveButton, &deleteButton, &editButton })
    {
        NamLookAndFeel::setVariant (*b, "ghost");
        addAndMakeVisible (*b);
    }
    newButton.setTooltip ("Start a new gear profile");
    saveButton.setTooltip ("Save brand, model and controls (with current values) to the library");
    deleteButton.setTooltip ("Delete this profile from the library");
    editButton.setTooltip ("Add, remove and configure the controls");

    newButton.onClick = [this] { confirmDiscard ("start a new profile", [this] { newProfile(); }); };
    saveButton.onClick = [this] { saveProfile(); };
    deleteButton.onClick = [this] { deleteProfile(); };
    editButton.onClick = [this] { if (onEditControls) onEditControls(); };

    styleEditor (brandEditor, "Brand, e.g. Boss");
    styleEditor (modelEditor, "Model, e.g. BD2");
    brandEditor.onTextChange = [this] { profile.brand = brandEditor.getText(); changed(); };
    modelEditor.onTextChange = [this] { profile.model = modelEditor.getText(); changed(); };
    addAndMakeVisible (brandEditor);
    addAndMakeVisible (modelEditor);

    viewport.setViewedComponent (&grid, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (8);
    addAndMakeVisible (viewport);
}

void GearCard::restoreSession()
{
    const auto json = ctx.settings.getValue (settingsKeysGear::currentGear);
    const File file (ctx.settings.getValue (settingsKeysGear::currentGearFile));

    if (json.isNotEmpty())
        profile = GearProfile::fromJson (json);
    else
        profile = GearProfile::makeDefault();

    currentFile = file.existsAsFile() ? file : File();

    if (currentFile.existsAsFile())
        library.load (currentFile, savedState);
    else
        savedState = profile;

    brandEditor.setText (profile.brand, dontSendNotification);
    modelEditor.setText (profile.model, dontSendNotification);
    refreshLibrary();
    rebuildCells();
}

void GearCard::restoreSessionFrom (const GearProfile& p)
{
    profile = p;
    savedState = p;
    currentFile = File();
    brandEditor.setText (profile.brand, dontSendNotification);
    modelEditor.setText (profile.model, dontSendNotification);
    refreshLibrary();
    rebuildCells();
}

void GearCard::changed()
{
    persistSession();
    if (onProfileChanged) onProfileChanged();
    repaint();
}

void GearCard::persistSession()
{
    ctx.settings.setValue (settingsKeysGear::currentGear, profile.toJson (true));
    ctx.settings.setValue (settingsKeysGear::currentGearFile, currentFile.getFullPathName());
}

bool GearCard::isDirty() const
{
    if (currentFile.existsAsFile())
        return ! profile.sameDefinitionAs (savedState);

    return profile.hasName();
}

void GearCard::refreshLibrary()
{
    libraryFiles = library.list();
    libraryBox.clear (dontSendNotification);

    for (int i = 0; i < libraryFiles.size(); ++i)
        libraryBox.addItem (libraryFiles[i].getFileNameWithoutExtension(), i + 1);

    libraryBox.setSelectedId (libraryFiles.indexOf (currentFile) + 1, dontSendNotification);
    deleteButton.setEnabled (currentFile.existsAsFile());
    repaint();
}

void GearCard::rebuildCells()
{
    cells.clear();

    for (int i = 0; i < (int) profile.controls.size(); ++i)
        grid.addAndMakeVisible (cells.add (new ControlCell (profile, i, [this] { changed(); })));

    layoutGrid();
    changed();
}

void GearCard::setLocked (bool locked)
{
    for (auto* comp : std::initializer_list<Component*> { &libraryBox, &newButton, &saveButton, &deleteButton, &editButton,
                                                         &brandEditor, &modelEditor, &grid })
        comp->setEnabled (! locked);

    if (! locked)
        deleteButton.setEnabled (currentFile.existsAsFile());
}

void GearCard::confirmDiscard (const String& action, std::function<void()> then)
{
    if (! isDirty())
    {
        then();
        return;
    }

    auto options = MessageBoxOptions::makeOptionsOkCancel (MessageBoxIconType::QuestionIcon, "Unsaved gear changes",
                                                           "\"" + profile.displayName() + "\" has unsaved changes to its controls.\n"
                                                               "Discard them and " + action + "?",
                                                           "Discard", "Cancel", this);
    messageBox = NativeMessageBox::showScopedAsync (options, [this, then] (int result)
    {
        if (result == 1)
            then();
        else
            refreshLibrary();   // restore the combo selection
    });
}

void GearCard::loadFile (const File& file)
{
    GearProfile loaded;
    if (library.load (file, loaded).failed())
    {
        refreshLibrary();
        return;
    }

    profile = loaded;
    savedState = loaded;
    currentFile = file;
    brandEditor.setText (profile.brand, dontSendNotification);
    modelEditor.setText (profile.model, dontSendNotification);
    refreshLibrary();
    rebuildCells();
}

void GearCard::newProfile()
{
    profile = GearProfile::makeDefault();
    savedState = profile;
    currentFile = File();
    brandEditor.setText ({}, dontSendNotification);
    modelEditor.setText ({}, dontSendNotification);
    refreshLibrary();
    rebuildCells();
    brandEditor.grabKeyboardFocus();
}

void GearCard::saveProfile()
{
    const auto target = library.fileFor (profile);

    auto doSave = [this]
    {
        File saved;
        const auto result = library.save (profile, saved);

        if (result.failed())
        {
            messageBox = NativeMessageBox::showScopedAsync (
                MessageBoxOptions::makeOptionsOk (MessageBoxIconType::WarningIcon, "Cannot save gear", result.getErrorMessage(), {}, this),
                nullptr);
            return;
        }

        currentFile = saved;
        savedState = profile;
        refreshLibrary();
        changed();
    };

    if (profile.hasName() && target.existsAsFile() && target != currentFile)
    {
        auto options = MessageBoxOptions::makeOptionsOkCancel (MessageBoxIconType::QuestionIcon, "Replace gear profile?",
                                                               "\"" + target.getFileNameWithoutExtension() + "\" already exists in the library. Replace it?",
                                                               "Replace", "Cancel", this);
        messageBox = NativeMessageBox::showScopedAsync (options, [doSave] (int r) { if (r == 1) doSave(); });
        return;
    }

    doSave();
}

void GearCard::deleteProfile()
{
    if (! currentFile.existsAsFile())
        return;

    auto options = MessageBoxOptions::makeOptionsOkCancel (MessageBoxIconType::WarningIcon, "Delete gear profile?",
                                                           "Remove \"" + currentFile.getFileNameWithoutExtension()
                                                               + "\" from the library? Captures already recorded are not affected.",
                                                           "Delete", "Cancel", this);
    messageBox = NativeMessageBox::showScopedAsync (options, [this] (int r)
    {
        if (r != 1) return;
        library.remove (currentFile);
        currentFile = File();
        refreshLibrary();
        changed();
    });
}

void GearCard::layoutGrid()
{
    const int gap = 10;
    const int w = jmax (ControlCell::kWidth, viewport.getWidth() - viewport.getScrollBarThickness() - 2);
    const int cols = jmax (1, (w + gap) / (ControlCell::kWidth + gap));
    const int rowsNeeded = (cells.size() + cols - 1) / cols;

    grid.setSize (w, jmax (viewport.getHeight(), rowsNeeded * (ControlCell::kHeight + gap)));

    for (int i = 0; i < cells.size(); ++i)
        cells[i]->setBounds ((i % cols) * (ControlCell::kWidth + gap), (i / cols) * (ControlCell::kHeight + gap),
                             ControlCell::kWidth, ControlCell::kHeight);
}

void GearCard::resized()
{
    auto r = getLocalBounds().reduced (18);
    headerArea = r.removeFromTop (34);

    auto h = headerArea;
    deleteButton.setBounds (h.removeFromRight (76)); h.removeFromRight (6);
    saveButton.setBounds (h.removeFromRight (64));   h.removeFromRight (6);
    newButton.setBounds (h.removeFromRight (56));    h.removeFromRight (10);
    libraryBox.setBounds (h.removeFromRight (jmin (240, h.getWidth() - 150)));

    r.removeFromTop (12);
    fieldsArea = r.removeFromTop (18 + 36);
    auto f = fieldsArea.withTrimmedTop (18);
    editButton.setBounds (f.removeFromRight (136));
    f.removeFromRight (10);
    const int fw = (f.getWidth() - 10) / 2;
    brandEditor.setBounds (f.removeFromLeft (fw));
    f.removeFromLeft (10);
    modelEditor.setBounds (f);

    r.removeFromTop (14);
    viewport.setBounds (r);
    layoutGrid();
}

void GearCard::paint (Graphics& g)
{
    theme::fillPanel (g, getLocalBounds().toFloat());

    auto h = headerArea.toFloat();
    g.setColour (theme::warn);
    g.fillRoundedRectangle (h.getX(), h.getCentreY() - 7.0f, 3.0f, 14.0f, 1.5f);
    g.setColour (theme::text);
    g.setFont (theme::ui (14.0f, true).withExtraKerningFactor (0.05f));
    g.drawText ("GEAR", h.withTrimmedLeft (12.0f), Justification::centredLeft, false);

    const float tx = h.getX() + 12.0f + GlyphArrangement::getStringWidth (theme::ui (14.0f, true).withExtraKerningFactor (0.05f), "GEAR") + 10.0f;
    if (isDirty())
        theme::drawTag (g, "Unsaved", { tx, h.getCentreY() - 8.5f }, theme::warn);
    else if (currentFile.existsAsFile())
        theme::drawTag (g, "In library", { tx, h.getCentreY() - 8.5f }, theme::ok);

    theme::drawCaption (g, "Brand", brandEditor.getBounds().toFloat().translated (0, -18.0f).withHeight (16.0f));
    theme::drawCaption (g, "Model", modelEditor.getBounds().toFloat().translated (0, -18.0f).withHeight (16.0f));

    if (cells.isEmpty())
    {
        g.setColour (theme::textDim);
        g.setFont (theme::ui (13.0f));
        g.drawText ("No controls: use Edit controls to add knobs and switches.", viewport.getBounds().toFloat(), Justification::centred, true);
    }
}
