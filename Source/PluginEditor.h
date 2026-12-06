#pragma once
#include "PluginProcessor.h"
#include "Widgets.h"

class CrayonLookAndFeel : public juce::LookAndFeel_V4
{
public:
    CrayonLookAndFeel();
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    juce::Font getPopupMenuFont() override;
};

class MIDEsserEditor : public juce::AudioProcessorEditor,
                       private juce::ChangeListener,
                       private juce::Timer
{
public:
    explicit MIDEsserEditor (MIDEsserProcessor&);
    ~MIDEsserEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
    void timerCallback() override;
    void refresh();
    void showPresetMenu();
    void showMainMenu();
    void saveToFile();
    void loadFromFile();
    void showError (const juce::String& msg);

    MIDEsserProcessor& proc;
    CrayonLookAndFeel lnf;

    // toolbar
    widgets::IconButton undoBtn { widgets::IconButton::Undo, juce::Colour (0xffbfe3ff) },
                        redoBtn { widgets::IconButton::Redo, juce::Colour (0xffbfe3ff) },
                        prevBtn { widgets::IconButton::Prev, juce::Colour (0xffc9f0b0) },
                        nextBtn { widgets::IconButton::Next, juce::Colour (0xffc9f0b0) },
                        menuBtn { widgets::IconButton::Menu, juce::Colour (0xffe6d0ff) };
    juce::TextButton abBtn { "A -> B" }, setupBtn { "Setup A" }, saveBtn { "Save" };
    widgets::PresetBar presetBar;

    // controls
    widgets::FlipButton audioBtn;
    widgets::ValueWindow freqWin;
    widgets::FilterButton filterBtn;
    widgets::ChoiceButton monAudioBtn, monScBtn;
    widgets::ThresholdSlider threshSlider;
    widgets::MeterBar energyMeter { widgets::MeterBar::Energy, juce::Colour (0xff3a7bd5) },
                      attenMeter  { widgets::MeterBar::Atten,  juce::Colour (0xffe0463c) },
                      outMeter    { widgets::MeterBar::Output, juce::Colour (0xff3bb04a) };
    widgets::PeakBox energyBox, attenBox, outBox;

    float dispEnergy = -200.0f, dispAtten = 0.0f, dispOut = -200.0f;       // bar levels
    float markEnergy = -200.0f, markAtten = 0.0f, markOut = -200.0f;       // falling peak-hold lines
    int holdEnergy = 0, holdAtten = 0, holdOut = 0;                        // frames before a marker starts to fall
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltipWindow { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MIDEsserEditor)
};
