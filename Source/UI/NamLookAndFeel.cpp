#include "NamLookAndFeel.h"

#include "Theme.h"

NamLookAndFeel::NamLookAndFeel()
{
    using namespace juce;

    auto scheme = LookAndFeel_V4::getDarkColourScheme();
    scheme.setUIColour (ColourScheme::windowBackground, theme::bg);
    scheme.setUIColour (ColourScheme::widgetBackground, theme::panelRaised);
    scheme.setUIColour (ColourScheme::menuBackground, theme::panelRaised);
    scheme.setUIColour (ColourScheme::outline, theme::border);
    scheme.setUIColour (ColourScheme::defaultText, theme::text);
    scheme.setUIColour (ColourScheme::defaultFill, theme::accent);
    scheme.setUIColour (ColourScheme::highlightedText, theme::bg);
    scheme.setUIColour (ColourScheme::highlightedFill, theme::accent);
    scheme.setUIColour (ColourScheme::menuText, theme::text);
    setColourScheme (scheme);

    setColour (ResizableWindow::backgroundColourId, theme::bg);
    setColour (DocumentWindow::textColourId, theme::textDim);

    setColour (TextButton::buttonColourId, theme::panelRaised);
    setColour (TextButton::buttonOnColourId, theme::accent);
    setColour (TextButton::textColourOffId, theme::text);
    setColour (TextButton::textColourOnId, theme::bg);

    setColour (ComboBox::backgroundColourId, theme::well);
    setColour (ComboBox::textColourId, theme::text);
    setColour (ComboBox::outlineColourId, theme::border);
    setColour (ComboBox::arrowColourId, theme::textDim);
    setColour (ComboBox::focusedOutlineColourId, theme::accent);

    setColour (PopupMenu::backgroundColourId, theme::panelRaised);
    setColour (PopupMenu::textColourId, theme::text);
    setColour (PopupMenu::highlightedBackgroundColourId, theme::accent.withAlpha (0.18f));
    setColour (PopupMenu::highlightedTextColourId, theme::text);
    setColour (PopupMenu::headerTextColourId, theme::textDim);

    setColour (TextEditor::backgroundColourId, theme::well);
    setColour (TextEditor::textColourId, theme::text);
    setColour (TextEditor::highlightColourId, theme::accent.withAlpha (0.3f));
    setColour (TextEditor::highlightedTextColourId, theme::text);
    setColour (TextEditor::outlineColourId, theme::border);
    setColour (TextEditor::focusedOutlineColourId, theme::accent);
    setColour (CaretComponent::caretColourId, theme::accent);

    setColour (Label::textColourId, theme::text);
    setColour (ToggleButton::textColourId, theme::text);
    setColour (ToggleButton::tickColourId, theme::accent);

    setColour (TooltipWindow::backgroundColourId, theme::panelRaised);
    setColour (TooltipWindow::textColourId, theme::text);
    setColour (TooltipWindow::outlineColourId, theme::borderHi);

    setColour (AlertWindow::backgroundColourId, theme::panelRaised);
    setColour (AlertWindow::textColourId, theme::text);
    setColour (AlertWindow::outlineColourId, theme::borderHi);

    setColour (ScrollBar::thumbColourId, theme::borderHi);

    setDefaultSansSerifTypefaceName (Font::getDefaultSansSerifFontName());
}

//==============================================================================
void NamLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                                           bool highlighted, bool down)
{
    using namespace juce;

    const auto variant = b.getProperties()["variant"].toString();
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const float radius = 7.0f;
    const bool enabled = b.isEnabled();

    if (variant == "tab")
    {
        if (b.getToggleState())
        {
            g.setColour (theme::panelRaised);
            g.fillRoundedRectangle (r, radius);
            g.setColour (theme::borderHi);
            g.drawRoundedRectangle (r, radius, 1.0f);

            g.setColour (theme::accent);
            g.fillRoundedRectangle (r.removeFromBottom (2.0f).reduced (r.getWidth() * 0.3f, 0), 1.0f);
        }
        else if (highlighted)
        {
            g.setColour (theme::panelRaised.withAlpha (0.5f));
            g.fillRoundedRectangle (r, radius);
        }
        return;
    }

    if (variant == "seg")
    {
        const bool on = b.getToggleState();
        g.setColour (on ? theme::accent.withAlpha (0.20f) : (highlighted ? theme::panelRaised : theme::well));
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (on ? theme::accent : theme::border);
        g.drawRoundedRectangle (r, 5.0f, 1.0f);
        juce::ignoreUnused (down, enabled);
        return;
    }

    Colour fill, outline;

    if (variant == "primary")       { fill = theme::accent;  outline = theme::accent; }
    else if (variant == "danger")   { fill = theme::danger;  outline = theme::danger; }
    else if (variant == "ghost")    { fill = Colours::transparentBlack; outline = theme::borderHi; }
    else                            { fill = theme::panelRaised; outline = theme::borderHi; }

    if (! enabled)
    {
        fill = fill.isTransparent() ? fill : theme::panelRaised.withAlpha (0.6f);
        outline = theme::border;
    }
    else if (down)
    {
        fill = fill.isTransparent() ? theme::panelRaised : fill.darker (0.25f);
    }
    else if (highlighted)
    {
        fill = fill.isTransparent() ? theme::panelRaised.withAlpha (0.6f) : fill.brighter (0.12f);
        outline = outline.brighter (0.25f);
    }

    g.setColour (fill);
    g.fillRoundedRectangle (r, radius);
    g.setColour (outline);
    g.drawRoundedRectangle (r, radius, 1.0f);
}

juce::Font NamLookAndFeel::getTextButtonFont (juce::TextButton& b, int height)
{
    const auto variant = b.getProperties()["variant"].toString();

    if (variant == "tab")
        return theme::caption (12.0f);

    if (variant == "seg")
        return theme::ui (11.5f, true);

    return theme::ui (juce::jmin (14.0f, (float) height * 0.42f), true).withExtraKerningFactor (0.04f);
}

void NamLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool highlighted, bool)
{
    using namespace juce;

    const auto variant = b.getProperties()["variant"].toString();
    Colour c = theme::text;

    if (variant == "primary" || variant == "danger")
        c = theme::bg;
    else if (variant == "tab")
        c = b.getToggleState() ? theme::text : (highlighted ? theme::textDim.brighter (0.3f) : theme::textDim);
    else if (variant == "seg")
        c = b.getToggleState() ? theme::accent : theme::textDim;

    if (! b.isEnabled())
        c = theme::textFaint;

    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.setColour (c);
    g.drawText (b.getButtonText(), b.getLocalBounds().reduced (8, 0), Justification::centred, true);
}

//==============================================================================
void NamLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool)
{
    using namespace juce;

    // iOS-style switch on the left, label on the right
    auto bounds = b.getLocalBounds().toFloat();
    auto sw = bounds.removeFromLeft (34.0f).withSizeKeepingCentre (30.0f, 17.0f);
    const bool on = b.getToggleState();

    g.setColour (on ? theme::accent : theme::borderHi);
    g.fillRoundedRectangle (sw, 8.5f);

    auto knob = Rectangle<float> (13.0f, 13.0f).withCentre ({ on ? sw.getRight() - 8.5f : sw.getX() + 8.5f, sw.getCentreY() });
    g.setColour (on ? theme::bg : (highlighted ? theme::text : theme::textDim));
    g.fillEllipse (knob);

    g.setColour (b.isEnabled() ? theme::text : theme::textFaint);
    g.setFont (theme::ui (13.0f));
    g.drawText (b.getButtonText(), bounds.withTrimmedLeft (6.0f), Justification::centredLeft, true);
}

//==============================================================================
void NamLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool,
                                   int, int, int, int, juce::ComboBox& box)
{
    using namespace juce;

    auto r = Rectangle<float> (0, 0, (float) width, (float) height).reduced (0.5f);
    g.setColour (theme::well);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (box.hasKeyboardFocus (true) ? theme::accent.withAlpha (0.7f)
                 : box.isMouseOver (true) ? theme::borderHi : theme::border);
    g.drawRoundedRectangle (r, 6.0f, 1.0f);

    Path arrow;
    const float cx = (float) width - 15.0f, cy = (float) height * 0.5f;
    arrow.startNewSubPath (cx - 4.0f, cy - 2.0f);
    arrow.lineTo (cx, cy + 2.5f);
    arrow.lineTo (cx + 4.0f, cy - 2.0f);
    g.setColour (box.isEnabled() ? theme::textDim : theme::textFaint);
    g.strokePath (arrow, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
}

juce::Font NamLookAndFeel::getComboBoxFont (juce::ComboBox&)
{
    return theme::ui (13.5f);
}

void NamLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (4, 1, box.getWidth() - 28, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

void NamLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (theme::panelRaised);
    g.setColour (theme::borderHi);
    g.drawRect (0, 0, width, height, 1);
}

juce::Font NamLookAndFeel::getPopupMenuFont()
{
    return theme::ui (14.0f);
}

//==============================================================================
void NamLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor&)
{
    g.setColour (theme::well);
    g.fillRoundedRectangle (juce::Rectangle<float> (0, 0, (float) width, (float) height).reduced (0.5f), 6.0f);
}

void NamLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& ed)
{
    const auto c = ed.hasKeyboardFocus (true) ? theme::accent.withAlpha (0.8f) : theme::border;
    g.setColour (c);
    g.drawRoundedRectangle (juce::Rectangle<float> (0, 0, (float) width, (float) height).reduced (0.5f), 6.0f,
                            ed.hasKeyboardFocus (true) ? 1.4f : 1.0f);
}

void NamLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                                       float startAngle, float endAngle, juce::Slider& s)
{
    using namespace juce;

    auto bounds = Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (4.0f);
    const float size = jmin (bounds.getWidth(), bounds.getHeight());
    auto area = bounds.withSizeKeepingCentre (size, size);
    const auto centre = area.getCentre();
    const float arcRadius = size * 0.5f - 3.0f;
    const float angle = startAngle + pos * (endAngle - startAngle);
    const auto accent = s.isEnabled() ? theme::accent : theme::textFaint;

    // track + value arcs
    Path track;
    track.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
    g.setColour (theme::well);
    g.strokePath (track, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::rounded));

    Path value;
    value.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, angle, true);
    g.setColour (accent);
    g.strokePath (value, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::rounded));

    // knob body
    const float bodyRadius = arcRadius - 8.0f;
    auto body = Rectangle<float> (bodyRadius * 2.0f, bodyRadius * 2.0f).withCentre (centre);
    g.setGradientFill (ColourGradient (theme::borderHi.brighter (0.15f), body.getX(), body.getY(),
                                       theme::panel, body.getRight(), body.getBottom(), false));
    g.fillEllipse (body);
    g.setColour (theme::border.darker (0.3f));
    g.drawEllipse (body, 1.0f);

    // pointer
    const Point<float> tip (centre.x + (bodyRadius - 4.0f) * std::sin (angle), centre.y - (bodyRadius - 4.0f) * std::cos (angle));
    const Point<float> base (centre.x + bodyRadius * 0.25f * std::sin (angle), centre.y - bodyRadius * 0.25f * std::cos (angle));
    g.setColour (s.isEnabled() ? theme::text : theme::textFaint);
    g.drawLine ({ base, tip }, 2.4f);
}

juce::Label* NamLookAndFeel::createSliderTextBox (juce::Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setFont (theme::mono (14.0f, true));
    l->setColour (juce::Label::textColourId, theme::text);
    l->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    l->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    l->setColour (juce::Label::backgroundWhenEditingColourId, theme::well);
    l->setColour (juce::Label::outlineWhenEditingColourId, theme::accent);
    l->setColour (juce::Label::textWhenEditingColourId, theme::text);
    return l;
}

void NamLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height,
                                    bool vertical, int thumbStart, int thumbSize, bool over, bool)
{
    juce::Rectangle<int> thumb = vertical ? juce::Rectangle<int> (x, thumbStart, width, thumbSize)
                                          : juce::Rectangle<int> (thumbStart, y, thumbSize, height);
    g.setColour (over ? theme::textFaint : theme::borderHi);
    g.fillRoundedRectangle (thumb.toFloat().reduced (2.0f), 3.0f);
}
