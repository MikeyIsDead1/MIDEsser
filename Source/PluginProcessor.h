#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <atomic>
#include <vector>

namespace mides
{
// ---- Design choices. Waves does not publish these for DeEsser, so they are set here, in one place. ----
// Split crossover sits half an octave below Freq: the manual says the default 5506 Hz 'will attenuate down to
// about 3 kHz, the main attenuation taking place from 5 kHz up', with less and less maximum reduction below Freq.
constexpr double kCrossoverRatio = 0.70710678;
constexpr float kLookaheadMs   = 1.5f;    // audio is delayed so gain reduction lands before the 'ess' does
constexpr float kEnergyMs      = 1.0f;    // RMS window of the sidechain energy detector
constexpr float kAttackMs      = 0.4f;    // gain-reduction attack (smoothing of the compressor output)
constexpr float kReleaseMs     = 40.0f;   // gain-reduction release
constexpr float kRatioInverse  = 0.0f;    // 1/ratio above threshold: 0 = infinite ratio (hard limit of the sidechain energy)
constexpr double kButterQ1     = 0.54119610;   // 4th-order Butterworth, section Qs
constexpr double kButterQ2     = 1.30656296;
constexpr double kBandQ        = 3.0;     // each of the two cascaded band-pass sections (narrow band)

constexpr float kFreqMin = 2000.0f, kFreqMax = 16000.0f, kFreqDefault = 5506.0f;   // Waves: 2-16 kHz, default 5506 Hz
constexpr float kThreshMin = -80.0f;       // Waves threshold scale: 0 to -80 dB

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    inline float process (float x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return (float) y;
    }
    void reset() noexcept { z1 = z2 = 0; }
    void setLowpass (double fs, double f, double q);
    void setHighpass (double fs, double f, double q);
    void setBandpass (double fs, double f, double q);   // 0 dB peak gain
};

struct FactoryPreset { const char* name; float freq; bool bandpass; bool split; };
extern const FactoryPreset kFactoryPresets[5];
} // namespace mides

//==============================================================================
class MIDEsserProcessor : public juce::AudioProcessor,
                          public juce::ChangeBroadcaster
{
public:
    MIDEsserProcessor();
    ~MIDEsserProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "MIDEsser"; }
    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.1; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //== meters (read by the editor) ===========================================
    float getEnergyDb() const    { return energyNow.load(); }    // sidechain energy, dBFS
    float getAttenDb() const     { return attenNow.load(); }     // gain reduction, dB (>= 0)
    float getOutputDb() const    { return outNow.load(); }       // output peak, dBFS
    float getEnergyHold() const  { return energyHold.load(); }
    float getAttenHold() const   { return attenHold.load(); }
    float getOutputHold() const  { return outHold.load(); }
    // highest value since the last call (then resets) - the editor uses these so no peak between two screen frames is missed
    float takeEnergyPeak() { return energyAcc.exchange (-200.0f); }
    float takeAttenPeak()  { return attenAcc.exchange (0.0f); }
    float takeOutputPeak() { return outAcc.exchange (-200.0f); }
    void resetEnergyHold() { energyHold.store (-200.0f); }
    void resetAttenHold()  { attenHold.store (0.0f); }
    void resetOutputHold() { outHold.store (-200.0f); }

    //== presets / A-B / undo ===================================================
    juce::StringArray getPresetNames() const;                    // factory first, then user presets
    int  getNumFactoryPresets() const { return 5; }
    void loadPresetByIndex (int index);
    void stepPreset (int delta);
    juce::Result savePresetFile (const juce::File&);
    juce::Result loadPresetFile (const juce::File&);
    static juce::File getUserPresetFolder();
    juce::String getPresetName() const { return presetName[(size_t) activeSetup]; }
    void resetToDefault();

    bool isSetupB() const { return activeSetup == 1; }
    void toggleSetup();
    void copyToOtherSetup();

    juce::UndoManager& getUndo() { return undoManager; }

    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void applyParams (float freq, bool bandpass, bool split, float thresh);

    struct Channel
    {
        mides::Biquad hp[2], bp[2], xlo[2], xhi[2];
        std::vector<float> xDelay, sDelay;
    };
    std::array<Channel, 2> ch;
    int delayLen = 1, delayPos = 0;

    double sampleRate = 44100.0;
    double lastCoefFreq = -1.0;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> freqSmooth;
    float energyState = 0.0f, reduction = 0.0f;
    float energyCoef = 0, attackCoef = 0, releaseCoef = 0;

    void updateCoefficients (double freq);

    std::atomic<float>* threshP = nullptr; std::atomic<float>* freqP = nullptr;
    std::atomic<float>* splitP = nullptr;  std::atomic<float>* bandpassP = nullptr; std::atomic<float>* monitorP = nullptr;

    std::atomic<float> energyNow { -200.0f }, attenNow { 0.0f }, outNow { -200.0f };
    std::atomic<float> energyHold { -200.0f }, attenHold { 0.0f }, outHold { -200.0f };
    std::atomic<float> energyAcc { -200.0f }, attenAcc { 0.0f }, outAcc { -200.0f };

    juce::ValueTree setupSlot[2];
    juce::String presetName[2] { "Default Preset", "Default Preset" };
    int activeSetup = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MIDEsserProcessor)
};
