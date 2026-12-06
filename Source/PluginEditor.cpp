#include "PluginEditor.h"

using namespace crayon;

//==============================================================================
CrayonLookAndFeel::CrayonLookAndFeel()
{
    setColour (juce::PopupMenu::backgroundColourId, paper);
    setColour (juce::PopupMenu::textColourId, ink);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xffffd966));
    setColour (juce::PopupMenu::highlightedTextColourId, ink);
    setColour (juce::AlertWindow::backgroundColourId, paper);
    setColour (juce::AlertWindow::textColourId, ink);
    setColour (juce::AlertWindow::outlineColourId, ink);
    setColour (juce::TextButton::textColourOffId, ink);
    setColour (juce::TextButton::textColourOnId, ink);
    setColour (juce::TooltipWindow::backgroundColourId, paper);
    setColour (juce::TooltipWindow::textColourId, ink);
    setColour (juce::TooltipWindow::outlineColourId, ink);
}

juce::Font CrayonLookAndFeel::getTextButtonFont (juce::TextButton&, int h) { return font ((float) h * 0.5f); }
juce::Font CrayonLookAndFeel::getPopupMenuFont() { return font (16.0f); }

void CrayonLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bg,
                                              bool highlighted, bool down)
{
    auto p = wobblyRect (b.getLocalBounds().toFloat().reduced (2.0f), seedOf (&b), 1.5f);
    g.setColour (down ? bg.darker (0.2f) : (highlighted ? bg.brighter (0.15f) : bg));
    g.fillPath (p);
    scribble (g, p, ink, 2.4f);
}

//==============================================================================
MIDEsserEditor::MIDEsserEditor (MIDEsserProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      audioBtn (*p.apvts.getParameter ("split"), &p.undoManager, "Split", "Wide", juce::Colour (0xffbfe3ff)),
      freqWin (*p.apvts.getParameter ("freq"), &p.undoManager),
      filterBtn (*p.apvts.getParameter ("bandpass"), &p.undoManager),
      monAudioBtn (*p.apvts.getParameter ("monitor"), &p.undoManager, false, "Audio", juce::Colour (0xffffe14d)),
      monScBtn (*p.apvts.getParameter ("monitor"), &p.undoManager, true, "S Chain", juce::Colour (0xffffe14d)),
      threshSlider (*p.apvts.getParameter ("thresh"), &p.undoManager)
{
    setLookAndFeel (&lnf);

    for (auto* c : std::initializer_list<juce::Component*> { &undoBtn, &redoBtn, &prevBtn, &nextBtn, &menuBtn, &abBtn, &setupBtn, &saveBtn,
                                                              &presetBar, &audioBtn, &freqWin, &filterBtn, &monAudioBtn, &monScBtn,
                                                              &threshSlider, &energyMeter, &attenMeter, &outMeter, &energyBox, &attenBox, &outBox })
        addAndMakeVisible (*c);

    abBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xffffe08a));
    setupBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xffffb3b3));
    saveBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xffc9f0b0));

    undoBtn.setTooltip ("Undo");
    redoBtn.setTooltip ("Redo");
    prevBtn.setTooltip ("Previous preset");
    nextBtn.setTooltip ("Next preset");
    abBtn.setTooltip ("Copy this setup to the other one (A/B compare)");
    setupBtn.setTooltip ("Switch between setup A and setup B");
    saveBtn.setTooltip ("Save the current settings as a preset file");

    undoBtn.onClick  = [this] { proc.getUndo().undo(); refresh(); };
    redoBtn.onClick  = [this] { proc.getUndo().redo(); refresh(); };
    prevBtn.onClick  = [this] { proc.stepPreset (-1); };
    nextBtn.onClick  = [this] { proc.stepPreset (1); };
    abBtn.onClick    = [this] { proc.copyToOtherSetup(); };
    setupBtn.onClick = [this] { proc.toggleSetup(); };
    saveBtn.onClick  = [this] { saveToFile(); };
    menuBtn.onClick  = [this] { showMainMenu(); };
    presetBar.onClick = [this] { showPresetMenu(); };

    energyBox.onReset = [this] { proc.resetEnergyHold(); };
    attenBox.onReset  = [this] { proc.resetAttenHold(); };
    outBox.onReset    = [this] { proc.resetOutputHold(); };
    energyBox.setTooltip ("Highest sidechain energy - click to reset");
    attenBox.setTooltip ("Highest attenuation - click to reset");
    outBox.setTooltip ("Highest output level - click to reset");

    proc.addChangeListener (this);
    refresh();
    setSize (520, 620);
    startTimerHz (30);
}

MIDEsserEditor::~MIDEsserEditor()
{
    stopTimer();
    proc.removeChangeListener (this);
    setLookAndFeel (nullptr);
}

void MIDEsserEditor::resized()
{
    const int y = 6, h = 34;
    undoBtn.setBounds (60, y, 40, h);   redoBtn.setBounds (102, y, 40, h);
    prevBtn.setBounds (146, y, 40, h);  nextBtn.setBounds (188, y, 40, h);
    abBtn.setBounds (236, y, 72, h);    setupBtn.setBounds (312, y, 84, h);
    saveBtn.setBounds (400, y, 56, h);  menuBtn.setBounds (460, y, 50, h);
    presetBar.setBounds (8, 46, 504, 38);

    audioBtn.setBounds   (22, 124, 112, 40);
    freqWin.setBounds    (22, 210, 112, 40);
    filterBtn.setBounds  (22, 292, 112, 40);
    monAudioBtn.setBounds (22, 428, 112, 38);
    monScBtn.setBounds    (22, 470, 112, 38);

    threshSlider.setBounds (160, 116, 76, 398);
    energyMeter.setBounds (244, 130, 74, 370);
    attenMeter.setBounds  (326, 130, 74, 370);
    outMeter.setBounds    (432, 130, 74, 370);
    energyBox.setBounds (236, 510, 50, 28);
    attenBox.setBounds  (318, 510, 50, 28);
    outBox.setBounds    (424, 510, 50, 28);
}

void MIDEsserEditor::paint (juce::Graphics& g)
{
    g.fillAll (paper);

    g.setColour (juce::Colour (0xff6ea8e0).withAlpha (0.16f));    // exercise-book lines
    for (int y = 28; y < getHeight(); y += 28)
        g.drawLine (0.0f, (float) y, (float) getWidth(), (float) y, 1.0f);

    // logo
    auto logo = wobblyEllipse (juce::Rectangle<float> (46.0f, 46.0f).withCentre ({ 31.0f, 25.0f }), 11, 1.6f);
    g.setColour (juce::Colour (0xffe0463c).withAlpha (0.85f));
    g.fillPath (logo);
    scribble (g, logo, ink, 2.6f);
    wonkyText (g, "MID", 31.0f, 12.0f, 22.0f, paper, 21, true);

    // column separators
    const juce::Colour sepCol = ink.withAlpha (0.5f);
    scribble (g, wobblyLine ({ 156.0f, 92.0f }, { 156.0f, 542.0f }, 31), sepCol, 2.4f);
    scribble (g, wobblyLine ({ 410.0f, 92.0f }, { 410.0f, 542.0f }, 32), sepCol, 2.4f);
    scribble (g, wobblyLine ({ 10.0f, 176.0f }, { 150.0f, 176.0f }, 33), sepCol, 2.4f);
    scribble (g, wobblyLine ({ 10.0f, 376.0f }, { 150.0f, 376.0f }, 34), sepCol, 2.4f);

    // labels
    wonkyText (g, "Audio",     84.0f, 94.0f, 24.0f, ink, 41, true);
    wonkyText (g, "Frequency", 84.0f, 182.0f, 24.0f, ink, 42, true);
    wonkyText (g, "SideChain", 84.0f, 262.0f, 24.0f, ink, 43, true);
    wonkyText (g, "Monitor",   84.0f, 388.0f, 24.0f, ink, 44, true);
    wonkyText (g, "Threshold", 212.0f, 92.0f, 24.0f, ink, 45, true);
    wonkyText (g, "Atten",     362.0f, 92.0f, 24.0f, ink, 46, true);
    wonkyText (g, "Output",    470.0f, 92.0f, 24.0f, ink, 47, true);

    // footer
    const auto foot = juce::Rectangle<float> (6.0f, 550.0f, (float) getWidth() - 12.0f, 62.0f);
    auto fp = wobblyRect (foot, 77, 1.8f);
    g.setColour (juce::Colour (0xff4a3b32));
    g.fillPath (fp);
    hatch (g, fp, juce::Colour (0xff6b564a), 78, 9.0f);
    scribble (g, fp, ink, 3.0f);
    wonkyText (g, "MIDEsser", (float) getWidth() - 120.0f, 566.0f, 32.0f, juce::Colour (0xfff7e6b8), 79, true);
    g.setColour (juce::Colour (0xfff7e6b8).withAlpha (0.8f));
    g.setFont (font (13.0f, false));
    g.drawText ("squash those esses!", 20, 574, 220, 18, juce::Justification::centredLeft);
}

void MIDEsserEditor::refresh()
{
    presetBar.setText ((proc.isSetupB() ? "B: " : "A: ") + proc.getPresetName());
    setupBtn.setButtonText (proc.isSetupB() ? "Setup B" : "Setup A");
    abBtn.setButtonText (proc.isSetupB() ? "B -> A" : "A -> B");
    undoBtn.setEnabled (proc.getUndo().canUndo());
    redoBtn.setEnabled (proc.getUndo().canRedo());
}

void MIDEsserEditor::timerCallback()
{
    // Meter ballistics. The processor hands over the highest value since the last frame, so a short peak between
    // two screen refreshes is never missed. The bar rises instantly and falls steadily; a marker line sticks at the
    // highest recent value for about a second and then falls more slowly.
    const float dt = 1.0f / 30.0f;
    auto step = [dt] (float taken, float& disp, float& mark, int& hold, float barFall, float markFall)
    {
        disp = taken > disp ? taken : juce::jmax (taken, disp - barFall * dt);
        if (taken >= mark)  { mark = taken; hold = 36; }
        else if (hold > 0)  { --hold; }
        else                { mark = juce::jmax (taken, mark - markFall * dt); }
    };
    step (proc.takeEnergyPeak(), dispEnergy, markEnergy, holdEnergy, 60.0f, 30.0f);
    step (proc.takeAttenPeak(),  dispAtten,  markAtten,  holdAtten,  30.0f, 12.0f);
    step (proc.takeOutputPeak(), dispOut,    markOut,    holdOut,    30.0f, 15.0f);

    energyMeter.setLevels (dispEnergy, markEnergy);
    attenMeter.setLevels (dispAtten, markAtten);
    outMeter.setLevels (dispOut, markOut);

    auto txt = [] (float db) { return db < -100.0f ? juce::String ("-Inf") : juce::String (db, 1); };
    energyBox.setText (txt (proc.getEnergyHold()));
    outBox.setText (txt (proc.getOutputHold()));
    attenBox.setText (proc.getAttenHold() < 0.05f ? juce::String ("0.0") : "-" + juce::String (proc.getAttenHold(), 1));

    undoBtn.setEnabled (proc.getUndo().canUndo());
    redoBtn.setEnabled (proc.getUndo().canRedo());
}

//==============================================================================
void MIDEsserEditor::showError (const juce::String& msg)
{
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "MIDEsser", msg);
}

void MIDEsserEditor::showPresetMenu()
{
    juce::PopupMenu m;
    const auto names = proc.getPresetNames();
    const int numFactory = proc.getNumFactoryPresets();
    for (int i = 0; i < names.size(); ++i)
    {
        if (i == numFactory) m.addSeparator();
        m.addItem (i + 1, names[i], true, names[i] == proc.getPresetName());
    }
    m.addSeparator();
    m.addItem (1000, "Load from file...");

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetBar),
                     [safe = juce::Component::SafePointer<MIDEsserEditor> (this)] (int r)
                     {
                         if (safe == nullptr || r == 0) return;
                         if (r == 1000) safe->loadFromFile();
                         else safe->proc.loadPresetByIndex (r - 1);
                     });
}

void MIDEsserEditor::showMainMenu()
{
    juce::PopupMenu m;
    m.addItem (1, "Load preset file...");
    m.addItem (2, "Save preset file...");
    m.addItem (3, "Open preset folder");
    m.addSeparator();
    m.addItem (4, "Reset to default");
    m.addSeparator();
    m.addItem (5, "About MIDEsser");

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&menuBtn),
                     [safe = juce::Component::SafePointer<MIDEsserEditor> (this)] (int r)
                     {
                         if (safe == nullptr) return;
                         if (r == 1) safe->loadFromFile();
                         if (r == 2) safe->saveToFile();
                         if (r == 3) { MIDEsserProcessor::getUserPresetFolder().createDirectory(); MIDEsserProcessor::getUserPresetFolder().revealToUser(); }
                         if (r == 4) safe->proc.resetToDefault();
                         if (r == 5)
                             juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "MIDEsser",
                                 "A crayon-drawn de-esser.\n\nThe sidechain (HighPass or BandPass filter) feeds an energy detector and a hard-knee "
                                 "compressor; its gain reduction is applied either to the whole signal (Wide) or only to the high band (Split).\n\n"
                                 "Click the numbers under the meters to reset their peak holds. Double-click the frequency to type one.");
                     });
}

void MIDEsserEditor::saveToFile()
{
    MIDEsserProcessor::getUserPresetFolder().createDirectory();
    chooser = std::make_unique<juce::FileChooser> ("Save preset as...", MIDEsserProcessor::getUserPresetFolder(), "*.mdpreset");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe = juce::Component::SafePointer<MIDEsserEditor> (this)] (const juce::FileChooser& fc)
                          {
                              if (safe == nullptr || fc.getResult() == juce::File()) return;
                              const auto r = safe->proc.savePresetFile (fc.getResult());
                              if (r.failed()) safe->showError (r.getErrorMessage());
                          });
}

void MIDEsserEditor::loadFromFile()
{
    MIDEsserProcessor::getUserPresetFolder().createDirectory();
    chooser = std::make_unique<juce::FileChooser> ("Open a preset", MIDEsserProcessor::getUserPresetFolder(), "*.mdpreset");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe = juce::Component::SafePointer<MIDEsserEditor> (this)] (const juce::FileChooser& fc)
                          {
                              if (safe == nullptr || fc.getResult() == juce::File()) return;
                              const auto r = safe->proc.loadPresetFile (fc.getResult());
                              if (r.failed()) safe->showError (r.getErrorMessage());
                          });
}
