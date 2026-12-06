#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace mides
{
// Factory presets from the Waves DeEsser manual (chapter 7): the difference between them is the starting
// frequency; all but Default use the BandPass sidechain filter and Split audio. The manual gives no threshold
// for any preset ("simply adjust the Threshold until some attenuation takes place"), so all start at 0 dB.
const FactoryPreset kFactoryPresets[5] = {
    { "Default Preset", 5506.0f, false, true },
    { "Male Ess",       4500.0f, true,  true },
    { "Male Shh",       3385.0f, true,  true },
    { "Female Ess",     6779.0f, true,  true },
    { "Female Shh",     5077.0f, true,  true }
};

void Biquad::setLowpass (double fs, double f, double q)
{
    const double w = 2.0 * juce::MathConstants<double>::pi * f / fs, c = std::cos (w), a = std::sin (w) / (2.0 * q), a0 = 1.0 + a;
    b0 = (1.0 - c) * 0.5 / a0; b1 = (1.0 - c) / a0; b2 = b0; a1 = -2.0 * c / a0; a2 = (1.0 - a) / a0;
}

void Biquad::setHighpass (double fs, double f, double q)
{
    const double w = 2.0 * juce::MathConstants<double>::pi * f / fs, c = std::cos (w), a = std::sin (w) / (2.0 * q), a0 = 1.0 + a;
    b0 = (1.0 + c) * 0.5 / a0; b1 = -(1.0 + c) / a0; b2 = b0; a1 = -2.0 * c / a0; a2 = (1.0 - a) / a0;
}

void Biquad::setBandpass (double fs, double f, double q)
{
    const double w = 2.0 * juce::MathConstants<double>::pi * f / fs, c = std::cos (w), a = std::sin (w) / (2.0 * q), a0 = 1.0 + a;
    b0 = a / a0; b1 = 0.0; b2 = -a / a0; a1 = -2.0 * c / a0; a2 = (1.0 - a) / a0;
}
} // namespace mides

using namespace mides;

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout MIDEsserProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "thresh", 1 }, "Threshold",
        juce::NormalisableRange<float> (kThreshMin, 0.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    juce::NormalisableRange<float> freqRange (
        kFreqMin, kFreqMax,
        [] (float s, float e, float p) { return s * std::pow (e / s, p); },
        [] (float s, float e, float v) { return std::log (juce::jlimit (s, e, v) / s) / std::log (e / s); },
        [] (float s, float e, float v) { return std::round (juce::jlimit (s, e, v)); });
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "freq", 1 }, "Frequency", freqRange, kFreqDefault,
        juce::AudioParameterFloatAttributes().withLabel ("Hz")
            .withStringFromValueFunction ([] (float v, int) { return juce::String ((int) std::round (v)); })));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "split", 1 }, "Audio", true,
        juce::AudioParameterBoolAttributes().withStringFromValueFunction ([] (bool v, int) { return v ? "Split" : "Wideband"; })));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "bandpass", 1 }, "SideChain", false,
        juce::AudioParameterBoolAttributes().withStringFromValueFunction ([] (bool v, int) { return v ? "BandPass" : "HighPass"; })));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "monitor", 1 }, "Monitor", false,
        juce::AudioParameterBoolAttributes().withStringFromValueFunction ([] (bool v, int) { return v ? "SideChain" : "Audio"; })));

    return layout;
}

MIDEsserProcessor::MIDEsserProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, &undoManager, "PARAMS", createLayout())
{
    threshP   = apvts.getRawParameterValue ("thresh");
    freqP     = apvts.getRawParameterValue ("freq");
    splitP    = apvts.getRawParameterValue ("split");
    bandpassP = apvts.getRawParameterValue ("bandpass");
    monitorP  = apvts.getRawParameterValue ("monitor");

    setupSlot[0] = setupSlot[1] = apvts.copyState();
    for (auto& c : ch) { c.xDelay.assign (2, 0.0f); c.sDelay.assign (2, 0.0f); }
}

bool MIDEsserProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto out = l.getMainOutputChannelSet();
    return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo()) && out == l.getMainInputChannelSet();
}

juce::AudioProcessorEditor* MIDEsserProcessor::createEditor() { return new MIDEsserEditor (*this); }

//==============================================================================
// DSP
//==============================================================================
void MIDEsserProcessor::updateCoefficients (double f)
{
    f = juce::jlimit ((double) kFreqMin, juce::jmin ((double) kFreqMax, 0.45 * sampleRate), f);
    lastCoefFreq = f;
    for (auto& c : ch)
    {
        c.hp[0].setHighpass (sampleRate, f, kButterQ1);  c.hp[1].setHighpass (sampleRate, f, kButterQ2);
        c.bp[0].setBandpass (sampleRate, f, kBandQ);     c.bp[1].setBandpass (sampleRate, f, kBandQ);
        // Linkwitz-Riley 4th order crossover (two cascaded 2nd-order Butterworth sections)
        const double fx = f * kCrossoverRatio;
        c.xlo[0].setLowpass (sampleRate, fx, 0.70710678); c.xlo[1].setLowpass (sampleRate, fx, 0.70710678);
        c.xhi[0].setHighpass (sampleRate, fx, 0.70710678); c.xhi[1].setHighpass (sampleRate, fx, 0.70710678);
    }
}

void MIDEsserProcessor::prepareToPlay (double sr, int)
{
    sampleRate = sr;
    delayLen = juce::jmax (1, (int) std::lround ((double) kLookaheadMs * 0.001 * sr));
    setLatencySamples (delayLen);

    for (auto& c : ch)
    {
        c.xDelay.assign ((size_t) delayLen + 1, 0.0f);
        c.sDelay.assign ((size_t) delayLen + 1, 0.0f);
        for (auto* b : { &c.hp[0], &c.hp[1], &c.bp[0], &c.bp[1], &c.xlo[0], &c.xlo[1], &c.xhi[0], &c.xhi[1] }) b->reset();
    }
    delayPos = 0;

    energyCoef  = (float) std::exp (-1.0 / ((double) kEnergyMs  * 0.001 * sr));
    attackCoef  = (float) std::exp (-1.0 / ((double) kAttackMs  * 0.001 * sr));
    releaseCoef = (float) std::exp (-1.0 / ((double) kReleaseMs * 0.001 * sr));
    energyState = 0.0f;
    reduction = 0.0f;

    freqSmooth.reset (sr, 0.02);
    freqSmooth.setCurrentAndTargetValue (freqP->load());
    updateCoefficients (freqP->load());
}

void MIDEsserProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int nCh = juce::jmin (2, buffer.getNumChannels());
    const int numSamples = buffer.getNumSamples();
    if (nCh == 0 || numSamples == 0) return;

    const float thr      = threshP->load();
    const bool split     = splitP->load() > 0.5f;
    const bool bandpass  = bandpassP->load() > 0.5f;
    const bool monitor   = monitorP->load() > 0.5f;
    freqSmooth.setTargetValue (freqP->load());

    float* d[2] = { buffer.getWritePointer (0), nCh > 1 ? buffer.getWritePointer (1) : nullptr };
    const int ringSize = delayLen + 1;

    float blockEnergy = -200.0f, blockRed = 0.0f, blockPeak = 0.0f;

    int i = 0;
    while (i < numSamples)
    {
        const int n = juce::jmin (16, numSamples - i);
        const float f = freqSmooth.skip (n);
        if (lastCoefFreq < 0.0 || std::abs ((double) f - lastCoefFreq) > lastCoefFreq * 0.0005)
            updateCoefficients (f);

        for (int k = 0; k < n; ++k, ++i)
        {
            // ---- sidechain: filter -> energy detector -> hard-knee compressor ----
            float power = 0.0f;
            for (int c = 0; c < nCh; ++c)
            {
                auto& cs = ch[(size_t) c];
                const float x = d[c][i];
                const float h = cs.hp[1].process (cs.hp[0].process (x));
                const float b = cs.bp[1].process (cs.bp[0].process (x));
                const float s = bandpass ? b : h;
                power = juce::jmax (power, s * s);           // channels are linked: the louder one drives both
                cs.xDelay[(size_t) delayPos] = x;
                cs.sDelay[(size_t) delayPos] = s;
            }

            energyState += (power - energyState) * (1.0f - energyCoef);
            const float energyDb = energyState > 1.0e-12f ? 10.0f * std::log10 (energyState) : -120.0f;

            const float over   = juce::jmax (0.0f, energyDb - thr);
            const float target = over * (1.0f - kRatioInverse);
            reduction = target + (reduction - target) * (target > reduction ? attackCoef : releaseCoef);
            const float gain = reduction > 0.001f ? std::pow (10.0f, -reduction * 0.05f) : 1.0f;

            blockEnergy = juce::jmax (blockEnergy, energyDb);
            blockRed    = juce::jmax (blockRed, reduction);

            // ---- audio path, delayed by the lookahead ----
            delayPos = (delayPos + 1) % ringSize;
            for (int c = 0; c < nCh; ++c)
            {
                auto& cs = ch[(size_t) c];
                const float xd = cs.xDelay[(size_t) delayPos];
                const float sd = cs.sDelay[(size_t) delayPos];
                const float lo = cs.xlo[1].process (cs.xlo[0].process (xd));
                const float hi = cs.xhi[1].process (cs.xhi[0].process (xd));

                const float out = monitor ? sd : (split ? lo + hi * gain : xd * gain);
                d[c][i] = out;
                blockPeak = juce::jmax (blockPeak, std::abs (out));
            }
        }
    }

    // ---- meters ----
    const float outDb = blockPeak > 1.0e-6f ? juce::Decibels::gainToDecibels (blockPeak) : -200.0f;
    energyNow.store (blockEnergy);
    attenNow.store (blockRed);
    outNow.store (outDb);
    if (blockEnergy > energyAcc.load()) energyAcc.store (blockEnergy);
    if (blockRed    > attenAcc.load())  attenAcc.store (blockRed);
    if (outDb       > outAcc.load())    outAcc.store (outDb);
    if (blockEnergy > energyHold.load()) energyHold.store (blockEnergy);
    if (blockRed    > attenHold.load())  attenHold.store (blockRed);
    if (outDb       > outHold.load())    outHold.store (outDb);
}

//==============================================================================
// Presets, A/B, state
//==============================================================================
void MIDEsserProcessor::applyParams (float freq, bool bandpass, bool split, float thresh)
{
    auto set = [this] (const char* id, float denormalised)
    {
        if (auto* p = apvts.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 (denormalised));
    };
    set ("freq", freq);
    set ("bandpass", bandpass ? 1.0f : 0.0f);
    set ("split", split ? 1.0f : 0.0f);
    set ("thresh", thresh);
    set ("monitor", 0.0f);
}

juce::File MIDEsserProcessor::getUserPresetFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
               .getChildFile ("MIDEsser").getChildFile ("Presets");
}

juce::StringArray MIDEsserProcessor::getPresetNames() const
{
    juce::StringArray names;
    for (auto& p : kFactoryPresets) names.add (p.name);

    auto files = getUserPresetFolder().findChildFiles (juce::File::findFiles, false, "*.mdpreset");
    files.sort();
    for (auto& f : files) names.add (f.getFileNameWithoutExtension());
    return names;
}

void MIDEsserProcessor::loadPresetByIndex (int index)
{
    if (juce::isPositiveAndBelow (index, 5))
    {
        undoManager.beginNewTransaction();
        const auto& p = kFactoryPresets[index];
        applyParams (p.freq, p.bandpass, p.split, 0.0f);
        presetName[(size_t) activeSetup] = p.name;
        sendChangeMessage();
        return;
    }

    auto files = getUserPresetFolder().findChildFiles (juce::File::findFiles, false, "*.mdpreset");
    files.sort();
    const int u = index - 5;
    if (juce::isPositiveAndBelow (u, files.size()))
        loadPresetFile (files[u]);
}

void MIDEsserProcessor::stepPreset (int delta)
{
    const auto names = getPresetNames();
    const int n = names.size();
    int idx = names.indexOf (presetName[(size_t) activeSetup]);
    idx = idx < 0 ? (delta > 0 ? 0 : n - 1) : (idx + delta + n) % n;
    loadPresetByIndex (idx);
}

void MIDEsserProcessor::resetToDefault() { loadPresetByIndex (0); }

juce::Result MIDEsserProcessor::savePresetFile (const juce::File& file)
{
    auto target = file.withFileExtension ("mdpreset");
    target.getParentDirectory().createDirectory();
    auto xml = apvts.copyState().createXml();
    if (xml == nullptr || ! xml->writeTo (target))
        return juce::Result::fail ("Couldn't write " + target.getFullPathName());

    presetName[(size_t) activeSetup] = target.getFileNameWithoutExtension();
    sendChangeMessage();
    return juce::Result::ok();
}

juce::Result MIDEsserProcessor::loadPresetFile (const juce::File& file)
{
    auto xml = juce::parseXML (file);
    if (xml == nullptr) return juce::Result::fail (file.getFileName() + " isn't a MIDEsser preset");

    auto tree = juce::ValueTree::fromXml (*xml);
    if (! tree.hasType (apvts.state.getType())) return juce::Result::fail (file.getFileName() + " isn't a MIDEsser preset");

    undoManager.beginNewTransaction();
    apvts.replaceState (tree);
    presetName[(size_t) activeSetup] = file.getFileNameWithoutExtension();
    sendChangeMessage();
    return juce::Result::ok();
}

void MIDEsserProcessor::toggleSetup()
{
    setupSlot[activeSetup] = apvts.copyState();
    activeSetup ^= 1;
    undoManager.beginNewTransaction();
    apvts.replaceState (setupSlot[activeSetup]);
    sendChangeMessage();
}

void MIDEsserProcessor::copyToOtherSetup()
{
    setupSlot[1 - activeSetup] = apvts.copyState();
    presetName[1 - activeSetup] = presetName[activeSetup];
    sendChangeMessage();
}

void MIDEsserProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    setupSlot[activeSetup] = apvts.copyState();

    juce::ValueTree root ("MIDESSER");
    root.setProperty ("setup", activeSetup, nullptr);
    root.setProperty ("nameA", presetName[0], nullptr);
    root.setProperty ("nameB", presetName[1], nullptr);

    juce::ValueTree a ("SETUP_A"), b ("SETUP_B");
    a.addChild (setupSlot[0].createCopy(), -1, nullptr);
    b.addChild (setupSlot[1].createCopy(), -1, nullptr);
    root.addChild (a, -1, nullptr);
    root.addChild (b, -1, nullptr);

    if (auto xml = root.createXml()) copyXmlToBinary (*xml, dest);
}

void MIDEsserProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName ("MIDESSER")) return;

    auto root = juce::ValueTree::fromXml (*xml);
    auto a = root.getChildWithName ("SETUP_A").getChild (0);
    auto b = root.getChildWithName ("SETUP_B").getChild (0);
    if (! a.isValid() || ! b.isValid()) return;

    setupSlot[0] = a;
    setupSlot[1] = b;
    activeSetup = juce::jlimit (0, 1, (int) root.getProperty ("setup", 0));
    presetName[0] = root.getProperty ("nameA", "Default Preset").toString();
    presetName[1] = root.getProperty ("nameB", "Default Preset").toString();

    apvts.replaceState (setupSlot[activeSetup]);
    undoManager.clearUndoHistory();
    sendChangeMessage();
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MIDEsserProcessor();
}
