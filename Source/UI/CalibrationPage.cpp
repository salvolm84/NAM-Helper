#include "CalibrationPage.h"

#include "NamLookAndFeel.h"
#include "Theme.h"

using namespace juce;

namespace
{
    const String kArrow = String (CharPointer_UTF8 ("\xe2\x86\x92"));   // →
    const String kDot   = String (CharPointer_UTF8 (" \xc2\xb7 "));     // ·
    const String kPm    = String (CharPointer_UTF8 ("\xc2\xb1"));       // ±

    void drawKeyValue (Graphics& g, Rectangle<float> row, const String& key, const String& value,
                       Colour valueColour = theme::text, const String& unit = {})
    {
        g.setFont (theme::ui (12.5f));
        g.setColour (theme::textDim);
        g.drawText (key, row, Justification::centredLeft, false);

        auto right = row;
        if (unit.isNotEmpty())
        {
            g.setFont (theme::ui (11.5f));
            g.setColour (theme::textFaint);
            g.drawText (unit, right.removeFromRight (40.0f), Justification::centredLeft, false);
        }

        g.setFont (theme::mono (14.0f, true));
        g.setColour (valueColour);
        g.drawText (value, right.withTrimmedRight (6.0f), Justification::centredRight, false);
    }

    void drawCardHeader (Graphics& g, Rectangle<float> r, const String& title, const String& subtitle, Colour accent)
    {
        g.setColour (accent);
        g.fillRoundedRectangle (r.getX(), r.getY() + 3.0f, 3.0f, 14.0f, 1.5f);
        g.setColour (theme::text);
        g.setFont (theme::ui (14.0f, true).withExtraKerningFactor (0.05f));
        g.drawText (title, r.withTrimmedLeft (12.0f).withHeight (20.0f), Justification::centredLeft, false);

        if (subtitle.isNotEmpty())
            theme::drawCaption (g, subtitle, r.withTrimmedLeft (12.0f).withTrimmedTop (20.0f).withHeight (16.0f), theme::textFaint);
    }

    void drawStepBadge (Graphics& g, Rectangle<float> r, int number, Colour c, bool done)
    {
        auto circle = Rectangle<float> (22.0f, 22.0f).withPosition (r.getX(), r.getY());
        g.setColour (done ? c : c.withAlpha (0.14f));
        g.fillEllipse (circle);
        g.setColour (done ? theme::bg : c);
        g.setFont (theme::ui (12.0f, true));
        g.drawText (String (number), circle, Justification::centred, false);
    }
}

//==============================================================================
ChannelCard::ChannelCard (AppContext& c, AudioEngine::Input w, String t, String r, Colour a)
    : ctx (c), which (w), title (std::move (t)), role (std::move (r)), accent (a)
{
    meter.setAccent (accent);
    addAndMakeVisible (meter);
}

void ChannelCard::refresh (float dt)
{
    meter.update (ctx.framePeak[which], dt);
    repaint (infoArea);
    repaint (getLocalBounds().removeFromTop (60));
}

void ChannelCard::resized()
{
    auto r = getLocalBounds().reduced (18);
    r.removeFromTop (52);
    meter.setBounds (r.removeFromLeft (54).withTrimmedBottom (4));
    r.removeFromLeft (18);
    infoArea = r;
}

void ChannelCard::paint (Graphics& g)
{
    theme::fillPanel (g, getLocalBounds().toFloat());

    auto r = getLocalBounds().toFloat().reduced (18.0f);
    drawCardHeader (g, r, title, role, accent);

    g.setColour (theme::textFaint);
    g.setFont (theme::ui (11.0f));
    g.drawText (ctx.inputName (which), r.withHeight (20.0f), Justification::centredRight, true);

    auto info = infoArea.toFloat();
    const int phys = ctx.physicalInput (which);
    const auto gain = ctx.gainFor (which);
    const bool calibrated = gain.has_value() && cal::isCalibratedGain (*gain);

    // Hardware gain
    theme::drawCaption (g, "Hardware gain", info.removeFromTop (16.0f));
    auto gainRow = info.removeFromTop (58.0f);

    g.setFont (theme::mono (44.0f, true));
    g.setColour (gain.has_value() ? theme::text : theme::textFaint);
    const String gainText = gain.has_value() ? String (*gain) : String (CharPointer_UTF8 ("\xe2\x80\x94"));
    const float gw = GlyphArrangement::getStringWidth (theme::mono (44.0f, true), gainText);
    g.drawText (gainText, gainRow, Justification::centredLeft, false);
    g.setFont (theme::ui (16.0f));
    g.setColour (theme::textDim);
    g.drawText ("dB", gainRow.withTrimmedLeft (gw + 6.0f).withTrimmedTop (14.0f), Justification::centredLeft, false);

    auto tagPos = Point<float> (info.getX(), info.getY() + 2.0f);
    if (phys == 0)
        theme::drawTag (g, "No hardware gain for this channel", tagPos, theme::warn);
    else if (! gain.has_value())
        theme::drawTag (g, "Unknown - CueMix offline", tagPos, theme::warn);
    else if (! calibrated)
        theme::drawTag (g, "Outside calibrated range 0-26 dB", tagPos, theme::danger);
    else
        theme::drawTag (g, "Live from CueMix", tagPos, theme::ok);

    info.removeFromTop (30.0f);
    g.setColour (theme::border);
    g.fillRect (info.removeFromTop (1.0f));
    info.removeFromTop (8.0f);

    const auto& t = ctx.trackers[which];
    const auto rowH = 26.0f;
    const bool signal = t.hasSignal();

    drawKeyValue (g, info.removeFromTop (rowH), "Peak (1 s avg)",
                  signal ? String (t.meanPeakDbfs(), 2) : String ("-inf"),
                  t.meanPeakDbfs() > -0.5 ? theme::danger : theme::text, "dBFS");
    drawKeyValue (g, info.removeFromTop (rowH), "RMS",
                  signal ? String (t.rmsDbfs(), 2) : String ("-inf"), theme::textDim, "dBFS");
    drawKeyValue (g, info.removeFromTop (rowH), "Frequency",
                  signal ? String (roundToInt (t.frequencyHz())) : String (CharPointer_UTF8 ("\xe2\x80\x94")),
                  theme::textDim, "Hz");

    info.removeFromTop (6.0f);
    g.setColour (theme::border);
    g.fillRect (info.removeFromTop (1.0f));
    info.removeFromTop (6.0f);

    const auto fs = calibrated ? cal::fullScaleDbu (phys, *gain) : std::nullopt;
    const auto ref = calibrated ? cal::referencePeakDbfs (phys, *gain) : std::nullopt;

    drawKeyValue (g, info.removeFromTop (rowH), "0 dBFS =", theme::dbOrDash (fs), accent, "dBu");
    drawKeyValue (g, info.removeFromTop (rowH), "-10 dBV ref " + kArrow, theme::dbOrDash (ref, 1, false), theme::textDim, "dBFS");

    if (ref.has_value() && signal && std::abs (t.frequencyHz() - 1000.0f) < 30.0f)
    {
        const double delta = t.meanPeakDbfs() - *ref;
        if (std::abs (delta) < 3.0)   // looks like the reference generator is connected
            drawKeyValue (g, info.removeFromTop (rowH), "Ref check " + String (CharPointer_UTF8 ("\xce\x94")),
                          theme::signedDb (delta, 2), std::abs (delta) < 0.2 ? theme::ok : theme::warn, "dB");
    }
}

//==============================================================================
SendCard::SendCard (AppContext& c) : ctx (c)
{
    const float levels[] = { -24.0f, -18.0f, -12.0f, -9.0f, -6.0f, -3.0f };
    for (auto l : levels)
        toneLevel.addItem (String ((int) l) + " dBFS", (int) -l);

    const float saved = (float) ctx.settings.getDoubleValue (settingsKeys::toneLevelDb, -12.0);
    toneLevel.setSelectedId (jlimit (3, 24, (int) -saved), dontSendNotification);
    if (toneLevel.getSelectedId() == 0)
        toneLevel.setSelectedId (12, dontSendNotification);

    toneLevel.onChange = [this]
    {
        const float db = (float) -toneLevel.getSelectedId();
        ctx.engine.setToneLevel (db);
        ctx.trackers[AudioEngine::calibrationInput].reset();
        ctx.settings.setValue (settingsKeys::toneLevelDb, db);
    };
    toneLevel.setTooltip ("Peak level of the 1 kHz sine on the send output. -12 dBFS is a safe default.");
    addAndMakeVisible (toneLevel);

    NamLookAndFeel::setVariant (toneButton, "primary");
    toneButton.onClick = [this] { toggleTone(); };
    addAndMakeVisible (toneButton);

    NamLookAndFeel::setVariant (lockButton, "ghost");
    lockButton.onClick = [this] { lockValue(); };
    addAndMakeVisible (lockButton);

    NamLookAndFeel::setVariant (analysisButton, "ghost");
    analysisButton.setButtonText ("REAMP BOX ANALYSIS  " + String (CharPointer_UTF8 ("\xe2\x80\xba")));
    analysisButton.setTooltip ("Same loopback: frequency response (Bode plot), THD, and fidelity with a WAV such as the NAM sweep");
    analysisButton.onClick = [this] { if (onOpenAnalysis) onOpenAnalysis(); };
    addAndMakeVisible (analysisButton);
}

void SendCard::toggleTone()
{
    if (ctx.engine.isToneOn())
    {
        ctx.engine.stopTone();
    }
    else
    {
        if (ctx.engine.getCaptureState() == AudioEngine::CaptureState::running)
            return;

        ctx.trackers[AudioEngine::calibrationInput].reset();
        ctx.engine.startTone ((float) -toneLevel.getSelectedId(), 1000.0f);
    }
    refresh();
}

void SendCard::lockValue()
{
    const auto value = ctx.liveSendLevelDbu();
    const auto status = evaluate();

    if (! value.has_value() || ! status.canLock)
        return;

    SendCalibration c;
    c.valid = true;
    c.sendDbu = *value;
    c.in2GainDb = ctx.gainFor (AudioEngine::calibrationInput).value_or (-1);
    c.toneDbfs = ctx.engine.getToneLevelDbfs();
    c.measuredDbfs = ctx.trackers[AudioEngine::calibrationInput].meanPeakDbfs();
    c.measuredAt = Time::getCurrentTime();
    c.outputChannel = ctx.sendOutputName();
    ctx.sendCal = c;
    ctx.saveSendCalibration();

    lockedFlashUntil = Time::getMillisecondCounterHiRes() + 1500.0;
}

SendCard::Status SendCard::evaluate() const
{
    const auto& t = ctx.trackers[AudioEngine::calibrationInput];
    const auto gain = ctx.gainFor (AudioEngine::calibrationInput);

    if (! ctx.engine.isDeviceOpen())                    return { "Audio device not running.", theme::danger, false };
    if (ctx.engine.getCaptureState() == AudioEngine::CaptureState::running)
                                                        return { "Capture in progress.", theme::textDim, false };
    if (! ctx.engine.isToneOn())                        return { "Start the tone to measure.", theme::textDim, false };
    if (ctx.physicalInput (AudioEngine::calibrationInput) == 0)
                                                        return { "The calibration input must be IN 1 or IN 2 (Settings).", theme::danger, false };
    if (! gain.has_value())                             return { "IN 2 gain unknown - open CueMix 5.", theme::warn, false };
    if (! cal::isCalibratedGain (*gain))                return { "IN 2 gain above 26 dB is not calibrated.", theme::danger, false };
    if (! t.hasSignal())                                return { "No signal on IN 2 - check the patch cable.", theme::warn, false };
    if (t.meanPeakDbfs() > -0.5)                        return { "IN 2 is clipping - lower the IN 2 gain or the tone level.", theme::danger, false };
    if (std::abs (t.frequencyHz() - 1000.0f) > 30.0f)   return { "IN 2 is not seeing the 1 kHz tone (" + String (roundToInt (t.frequencyHz())) + " Hz).", theme::warn, false };
    if (! t.isStable())                                 return { "Settling...", theme::textDim, false };
    if (t.meanPeakDbfs() < -40.0)                       return { "Stable, but low: raise IN 2 gain for a cleaner reading.", theme::warn, true };
    return { "Stable - ready to lock.", theme::ok, true };
}

void SendCard::refresh()
{
    const bool on = ctx.engine.isToneOn();
    toneButton.setButtonText (on ? "STOP TONE" : "PLAY TONE");
    NamLookAndFeel::setVariant (toneButton, on ? "danger" : "primary");
    toneButton.setEnabled (ctx.engine.isDeviceOpen()
                           && ctx.engine.getCaptureState() != AudioEngine::CaptureState::running);

    lockButton.setEnabled (evaluate().canLock);
    repaint();
}

void SendCard::resized()
{
    auto r = getLocalBounds().reduced (20);
    analysisButton.setBounds (r.getRight() - 200, r.getY(), 200, 30);
    r.removeFromTop (52);

    step1 = r.removeFromTop (62);
    step2 = r.removeFromTop (58);
    step3 = r;

    auto controls = step2.withTrimmedLeft (34).withTrimmedTop (24).withHeight (32);
    toneLevel.setBounds (controls.removeFromLeft (120));
    controls.removeFromLeft (10);
    toneButton.setBounds (controls.removeFromLeft (130));

    auto s3 = step3.withTrimmedLeft (34).withTrimmedTop (24);
    lockButton.setBounds (s3.getRight() - 150, s3.getY(), 150, 32);
    readout = s3;
}

void SendCard::paint (Graphics& g)
{
    theme::fillPanel (g, getLocalBounds().toFloat());

    auto r = getLocalBounds().toFloat().reduced (20.0f);
    drawCardHeader (g, r, "SEND LEVEL", "Loopback  " + ctx.sendOutputName() + "  " + kArrow + "  " + ctx.inputName (AudioEngine::calibrationInput),
                    theme::accent2);

    const auto& t = ctx.trackers[AudioEngine::calibrationInput];
    const bool toneOn = ctx.engine.isToneOn();
    const auto status = evaluate();

    auto stepTitle = [&g] (Rectangle<int> area, int n, const String& title, const String& sub, bool done)
    {
        auto a = area.toFloat();
        drawStepBadge (g, a, n, theme::accent2, done);
        g.setColour (theme::text);
        g.setFont (theme::ui (13.5f, true));
        g.drawText (title, a.withTrimmedLeft (34.0f).withHeight (22.0f), Justification::centredLeft, true);

        if (sub.isNotEmpty())
        {
            g.setColour (theme::textDim);
            g.setFont (theme::ui (12.0f));
            g.drawFittedText (sub, a.withTrimmedLeft (34.0f).withTrimmedTop (22.0f).toNearestInt(),
                              Justification::topLeft, 2, 1.0f);
        }
    };

    stepTitle (step1, 1, "Patch " + ctx.sendOutputName() + "  " + kArrow + "  " + ctx.inputName (AudioEngine::calibrationInput),
               "Measure where your gear's input is: if you reamp, patch the reamp box output into IN 2. "
               "Keep all output levels exactly as for the capture.", t.hasSignal() && toneOn);

    stepTitle (step2, 2, "Play the 1 kHz reference tone", {}, toneOn);

    if (toneOn)
    {
        auto live = Rectangle<float> ((float) toneButton.getRight() + 14.0f, (float) toneButton.getY(), 220.0f, 32.0f);
        theme::drawStatusDot (g, { live.getX() + 6.0f, live.getCentreY() }, theme::record, 3.5f);
        g.setColour (theme::text);
        g.setFont (theme::ui (12.0f));
        g.drawText ("Tone on " + ctx.sendOutputName(), live.withTrimmedLeft (18.0f), Justification::centredLeft, true);
    }

    stepTitle (step3, 3, "Read and lock the Send Level", {}, ctx.sendCal.valid);

    // Live readout
    auto ro = readout.toFloat();
    const auto live = ctx.liveSendLevelDbu();
    const bool flashing = Time::getMillisecondCounterHiRes() < lockedFlashUntil;

    g.setFont (theme::mono (40.0f, true));
    g.setColour (live.has_value() ? (flashing ? theme::ok : theme::accent2) : theme::textFaint);
    const String liveText = theme::dbOrDash (live);
    const float lw = GlyphArrangement::getStringWidth (theme::mono (40.0f, true), liveText);
    auto valueRow = ro.removeFromTop (48.0f);
    g.drawText (liveText, valueRow, Justification::centredLeft, false);
    g.setFont (theme::ui (15.0f));
    g.setColour (theme::textDim);
    g.drawText ("dBu", valueRow.withTrimmedLeft (lw + 8.0f).withTrimmedTop (12.0f), Justification::centredLeft, false);

    if (toneOn && t.hasSignal())
    {
        String detail = "IN 2 peak " + String (t.meanPeakDbfs(), 2) + " dBFS" + kDot + String (roundToInt (t.frequencyHz()))
                        + " Hz" + kDot + kPm + String (t.spreadDb() * 0.5, 2) + " dB";
        g.setFont (theme::mono (12.0f));
        g.setColour (theme::textDim);
        g.drawText (detail, ro.removeFromTop (18.0f), Justification::centredLeft, true);
    }
    else
    {
        ro.removeFromTop (18.0f);
    }

    ro.removeFromTop (6.0f);
    theme::drawStatusDot (g, { ro.getX() + 5.0f, ro.getY() + 9.0f }, flashing ? theme::ok : status.colour, 3.0f);
    g.setColour (flashing ? theme::ok : status.colour.interpolatedWith (theme::text, 0.25f));
    g.setFont (theme::ui (12.5f, true));
    g.drawText (flashing ? String ("Locked as Send Level.") : status.text, ro.removeFromTop (18.0f).withTrimmedLeft (16.0f),
                Justification::centredLeft, true);

    ro.removeFromTop (8.0f);
    g.setColour (theme::textFaint);
    g.setFont (theme::ui (11.5f));
    g.drawFittedText ("Send = FS(IN 2 @ gain) + measured peak - tone peak. The IN 2 gain is compensated, "
                      "so you can change it freely; any change to the output level means re-measuring.",
                      ro.toNearestInt(), Justification::topLeft, 3, 1.0f);
}

//==============================================================================
ResultCard::ResultCard (AppContext& c) : ctx (c)
{
    for (auto* b : { &copySend, &copyReturn })
    {
        NamLookAndFeel::setVariant (*b, "ghost");
        addAndMakeVisible (*b);
    }

    copySend.onClick   = [this] { copyValue (ctx.sendCal.valid ? std::optional<double> (ctx.sendCal.sendDbu) : std::nullopt, copySend); };
    copyReturn.onClick = [this] { copyValue (ctx.returnLevelDbu(), copyReturn); };
}

void ResultCard::copyValue (std::optional<double> v, TextButton& b)
{
    if (! v.has_value())
        return;

    SystemClipboard::copyTextToClipboard (String (*v, 2));
    b.setButtonText ("COPIED");
    Timer::callAfterDelay (1200, [safe = Component::SafePointer<TextButton> (&b)]
    {
        if (safe != nullptr) safe->setButtonText ("COPY");
    });
}

void ResultCard::refresh()
{
    copySend.setEnabled (ctx.sendCal.valid);
    copyReturn.setEnabled (ctx.returnLevelDbu().has_value());
    repaint();
}

void ResultCard::resized()
{
    auto r = getLocalBounds().reduced (20);
    r.removeFromTop (46);
    const int gap = 16;
    const int w = (r.getWidth() - gap) / 2;
    sendTile = r.removeFromLeft (w);
    r.removeFromLeft (gap);
    returnTile = r;

    copySend.setBounds (sendTile.getRight() - 86, sendTile.getY() + 14, 72, 28);
    copyReturn.setBounds (returnTile.getRight() - 86, returnTile.getY() + 14, 72, 28);
}

void ResultCard::paint (Graphics& g)
{
    theme::fillPanel (g, getLocalBounds().toFloat());
    auto r = getLocalBounds().toFloat().reduced (20.0f);
    drawCardHeader (g, r, "TONE3000 CALIBRATION", "Training settings  " + kArrow + "  Advanced  " + kArrow + "  Calibration", theme::accent);

    auto drawTile = [&g] (Rectangle<int> area, const String& caption, const String& key, std::optional<double> value,
                          const String& tag, Colour tagColour, const String& detail, Colour valueColour)
    {
        auto a = area.toFloat();
        theme::fillPanel (g, a, 10.0f, theme::well, theme::border);
        auto in = a.reduced (18.0f, 14.0f);

        auto top = in.removeFromTop (20.0f);
        theme::drawCaption (g, caption, top, theme::textDim);
        const float cw = GlyphArrangement::getStringWidth (theme::caption(), caption.toUpperCase());
        theme::drawTag (g, tag, { top.getX() + cw + 10.0f, top.getY() + 1.5f }, tagColour);

        g.setFont (theme::mono (11.0f));
        g.setColour (theme::textFaint);
        g.drawText (key, in.removeFromTop (16.0f), Justification::centredLeft, false);

        auto valueRow = in.removeFromTop (64.0f);
        const auto vf = theme::mono (54.0f, true);
        const String text = theme::dbOrDash (value);
        g.setFont (vf);
        g.setColour (value.has_value() ? valueColour : theme::textFaint);
        g.drawText (text, valueRow, Justification::centredLeft, false);
        g.setFont (theme::ui (18.0f));
        g.setColour (theme::textDim);
        g.drawText ("dBu", valueRow.withTrimmedLeft (GlyphArrangement::getStringWidth (vf, text) + 10.0f).withTrimmedTop (18.0f),
                    Justification::centredLeft, false);

        g.setFont (theme::ui (12.0f));
        g.setColour (theme::textDim);
        g.drawFittedText (detail, in.toNearestInt(), Justification::topLeft, 2, 1.0f);
    };

    // Send
    const auto& sc = ctx.sendCal;
    String sendDetail = "Not measured yet: run the loopback above and press Use this value.";
    String sendTag = "Not measured";
    Colour sendTagColour = theme::warn;

    if (sc.valid)
    {
        sendTag = "Locked";
        sendTagColour = theme::accent2;
        sendDetail = "Measured " + sc.measuredAt.formatted ("%d %b %H:%M") + kDot + "tone " + String (roundToInt (sc.toneDbfs)) + " dBFS on "
                     + sc.outputChannel + kDot + "IN 2 at " + String (sc.in2GainDb) + " dB";

        if (auto live = ctx.liveSendLevelDbu())
            sendDetail << "\nLive now: " << theme::signedDb (*live) << " dBu";
    }

    drawTile (sendTile, "Send level (dBu)", "input_level_dbu", sc.valid ? std::optional<double> (sc.sendDbu) : std::nullopt,
              sendTag, sendTagColour, sendDetail, theme::text);

    // Return
    const auto ret = ctx.returnLevelDbu();
    const auto gain = ctx.gainFor (AudioEngine::captureInput);
    String retDetail, retTag;
    Colour retTagColour;

    if (ret.has_value())
    {
        retTag = "Live";
        retTagColour = theme::ok;
        retDetail = "IN 1 at " + String (*gain) + " dB, follows the hardware gain. Set the IN 1 gain for the capture, then copy this value.";
    }
    else if (gain.has_value())
    {
        retTag = "Out of range";
        retTagColour = theme::danger;
        retDetail = "IN 1 at " + String (*gain) + " dB: only 0-26 dB is calibrated.";
    }
    else
    {
        retTag = "Unknown";
        retTagColour = theme::warn;
        retDetail = "IN 1 gain unknown: open CueMix 5 so the hardware gain can be read.";
    }

    drawTile (returnTile, "Return level (dBu)", "output_level_dbu", ret, retTag, retTagColour, retDetail, theme::text);
}

//==============================================================================
CalibrationPage::CalibrationPage (AppContext& c)
    : in1Card (c, AudioEngine::captureInput, "IN 1", "Capture return  (gear output)", theme::accent),
      in2Card (c, AudioEngine::calibrationInput, "IN 2", "Calibration input  (loopback)", theme::accent2),
      sendCard (c),
      resultCard (c),
      analysis (c)
{
    addAndMakeVisible (in1Card);
    addAndMakeVisible (in2Card);
    addAndMakeVisible (sendCard);
    addAndMakeVisible (resultCard);
    addChildComponent (analysis);

    sendCard.onOpenAnalysis = [this] { showAnalysis (true); };
    analysis.onBack = [this] { showAnalysis (false); };
}

void CalibrationPage::showAnalysis (bool show)
{
    showingAnalysis = show;
    for (Component* comp : std::initializer_list<Component*> { &in1Card, &in2Card, &sendCard, &resultCard })
        comp->setVisible (! show);
    analysis.setVisible (show);
    resized();
}

void CalibrationPage::showAnalysisDemo (bool fileMode)
{
    analysis.loadDemoContent (fileMode);
    showAnalysis (true);
}

void CalibrationPage::refresh (float dt)
{
    analysis.refresh (dt);   // always: a measurement keeps running if you switch away

    if (showingAnalysis)
        return;

    in1Card.refresh (dt);
    in2Card.refresh (dt);
    sendCard.refresh();
    resultCard.refresh();
}

void CalibrationPage::resized()
{
    auto r = getLocalBounds().reduced (20);
    const int gap = 16;

    auto bottom = r.removeFromBottom (jmax (230, r.getHeight() * 36 / 100));
    r.removeFromBottom (gap);

    const int channelW = jmax (300, r.getWidth() * 27 / 100);
    in1Card.setBounds (r.removeFromLeft (channelW));
    r.removeFromLeft (gap);
    in2Card.setBounds (r.removeFromLeft (channelW));
    r.removeFromLeft (gap);
    sendCard.setBounds (r);

    resultCard.setBounds (bottom);
    analysis.setBounds (getLocalBounds());
}
