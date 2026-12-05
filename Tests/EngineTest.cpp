// Headless test: de-esser DSP, meters, presets, A/B, undo, state.
#include "PluginProcessor.h"
#include <cstdio>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf ("FAIL  %s  (line %d)\n", #cond, __LINE__); ++failures; } else std::printf ("ok    %s\n", #cond); } while (0)

static const double FS = 48000.0;
static const int N = (int) (FS * 2.0);       // 2 s test signals

static std::vector<float> tone (double f, double amp, int n = N)
{
    std::vector<float> v ((size_t) n);
    for (int i = 0; i < n; ++i) v[(size_t) i] = (float) (amp * std::sin (2.0 * 3.14159265358979 * f * (double) i / FS));
    return v;
}
static std::vector<float> mix (std::vector<float> a, const std::vector<float>& b) { for (size_t i = 0; i < a.size(); ++i) a[i] += b[i]; return a; }

// amplitude of one frequency component over [from, to)
static double level (const std::vector<float>& x, double f, int from, int to)
{
    double I = 0, Q = 0;
    for (int i = from; i < to; ++i)
    {
        const double ph = 2.0 * 3.14159265358979 * f * (double) i / FS;
        I += x[(size_t) i] * std::sin (ph);  Q += x[(size_t) i] * std::cos (ph);
    }
    return 2.0 / (double) (to - from) * std::sqrt (I * I + Q * Q);
}
static double db (double a) { return 20.0 * std::log10 (juce::jmax (a, 1.0e-9)); }

static void setParam (MIDEsserProcessor& p, const char* id, float v)
{
    auto* prm = p.apvts.getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (v));
}
static float getParam (MIDEsserProcessor& p, const char* id) { auto* prm = p.apvts.getParameter (id); return prm->convertFrom0to1 (prm->getValue()); }

struct Out { std::vector<float> L, R; };
static Out run (MIDEsserProcessor& p, const std::vector<float>& L, const std::vector<float>& R, bool mono = false)
{
    p.prepareToPlay (FS, 512);
    Out o; o.L.resize (L.size()); o.R.resize (L.size());
    juce::AudioBuffer<float> b (mono ? 1 : 2, 512);
    juce::MidiBuffer m;
    for (size_t pos = 0; pos < L.size(); pos += 512)
    {
        const int n = (int) juce::jmin ((size_t) 512, L.size() - pos);
        b.setSize (mono ? 1 : 2, n, false, false, true);
        for (int i = 0; i < n; ++i) { b.setSample (0, i, L[pos + (size_t) i]); if (! mono) b.setSample (1, i, R[pos + (size_t) i]); }
        p.processBlock (b, m);
        for (int i = 0; i < n; ++i) { o.L[pos + (size_t) i] = b.getSample (0, i); if (! mono) o.R[pos + (size_t) i] = b.getSample (1, i); }
    }
    return o;
}
static std::unique_ptr<MIDEsserProcessor> make() { auto p = std::make_unique<MIDEsserProcessor>(); p->setRateAndBufferSizeDetails (FS, 512); return p; }

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    const int from = N / 2, to = N;

    // 1. latency is reported (lookahead)
    { auto p = make(); p->prepareToPlay (FS, 512); CHECK (p->getLatencySamples() == (int) std::lround (1.5e-3 * FS)); }

    // 2. transparent at threshold 0 dB: Wide is a pure delay, Split only adds the (flat) crossover phase
    {
        auto sig = mix (tone (1000, 0.3), mix (tone (7000, 0.2), tone (150, 0.2)));
        auto pw = make(); setParam (*pw, "split", 0.0f);
        auto ow = run (*pw, sig, sig);
        const int lat = pw->getLatencySamples();
        double maxDiff = 0; for (int i = lat + 10; i < N; ++i) maxDiff = juce::jmax (maxDiff, (double) std::abs (ow.L[(size_t) i] - sig[(size_t) (i - lat)]));
        CHECK (maxDiff < 1.0e-4);

        auto ps = make();
        auto os = run (*ps, sig, sig);
        CHECK (std::abs (db (level (os.L, 1000, from, to)) - db (level (sig, 1000, from, to))) < 0.1);
        CHECK (std::abs (db (level (os.L, 7000, from, to)) - db (level (sig, 7000, from, to))) < 0.1);
        CHECK (std::abs (db (level (os.L, 150, from, to)) - db (level (sig, 150, from, to))) < 0.1);
    }

    // 3. Split HighPass: a 12 kHz 'ess' is pulled down by (detector energy - threshold); the 200 Hz tone is untouched
    {
        auto sig = mix (tone (200, 0.25), tone (12000, 0.25));
        auto p = make();
        setParam (*p, "thresh", -30.0f);
        auto o = run (*p, sig, sig);
        const double red = db (level (sig, 12000, from, to)) - db (level (o.L, 12000, from, to));
        const double expected = (db (0.25) - 3.0103) + 30.0;                   // -15.05 dB energy vs -30 dB threshold
        CHECK (std::abs (red - expected) < 2.0);
        CHECK (std::abs (db (level (o.L, 200, from, to)) - db (level (sig, 200, from, to))) < 0.3);   // low band unaffected in Split
        CHECK (p->getAttenHold() > 10.0f && p->getAttenHold() < 20.0f);
        CHECK (p->getEnergyHold() > -20.0f);
        p->resetAttenHold(); CHECK (p->getAttenHold() == 0.0f);
        p->resetEnergyHold(); CHECK (p->getEnergyHold() < -100.0f);
    }

    // 3b. Split reach, per the manual: at default 5506 Hz a tone at Freq is reduced strongly, one ~an octave below hardly at all
    {
        auto at = [&] (double f)
        {
            auto sig = tone (f, 0.25);
            auto p = make(); setParam (*p, "thresh", -80.0f);        // deep threshold: the detector asks for far more than can be applied
            setParam (*p, "freq", 5506.0f); setParam (*p, "bandpass", 1.0f);
            // drive the detector with Freq itself, so reduction is requested; then measure what a tone at f receives
            auto drive = mix (sig, tone (5506, 0.25));
            auto o = run (*p, drive, drive);
            return db (level (drive, f, from, to)) - db (level (o.L, f, from, to));
        };
        const double nearFreq = at (6500.0), octaveBelow = at (2750.0);
        CHECK (nearFreq > 8.0);
        CHECK (octaveBelow < 3.0);
    }

    // 4. Wideband: the same threshold also pulls the low tone down
    {
        auto sig = mix (tone (200, 0.25), tone (8000, 0.25));
        auto p = make();
        setParam (*p, "thresh", -30.0f); setParam (*p, "split", 0.0f);
        auto o = run (*p, sig, sig);
        CHECK (db (level (sig, 200, from, to)) - db (level (o.L, 200, from, to)) > 12.0);
    }

    // 5. BandPass looks only around Freq; HighPass looks at everything above it
    {
        auto sig = tone (12000, 0.25);
        auto pb = make(); setParam (*pb, "thresh", -30.0f); setParam (*pb, "bandpass", 1.0f);
        auto ob = run (*pb, sig, sig);
        CHECK (db (level (sig, 12000, from, to)) - db (level (ob.L, 12000, from, to)) < 1.0);   // 12k is outside the narrow band: untouched

        auto ph = make(); setParam (*ph, "thresh", -30.0f);
        auto oh = run (*ph, sig, sig);
        CHECK (db (level (sig, 12000, from, to)) - db (level (oh.L, 12000, from, to)) > 10.0);

        auto sig2 = tone (5506, 0.25);
        auto pc = make(); setParam (*pc, "thresh", -30.0f); setParam (*pc, "bandpass", 1.0f);
        auto oc = run (*pc, sig2, sig2);
        CHECK (db (level (sig2, 5506, from, to)) - db (level (oc.L, 5506, from, to)) > 8.0);   // on-frequency: reduced
    }

    // 6. Monitor = SideChain: you hear the filtered detector signal (highs only), regardless of reduction
    {
        auto sig = mix (tone (200, 0.25), tone (8000, 0.25));
        auto p = make(); setParam (*p, "monitor", 1.0f);
        auto o = run (*p, sig, sig);
        CHECK (db (level (o.L, 8000, from, to)) > db (0.25) - 1.0);
        CHECK (db (level (o.L, 200, from, to)) < db (0.25) - 40.0);
    }

    // 7. stereo link: a loud 'ess' on L also pulls R down by the same amount, even though R alone is under threshold
    {
        auto L = tone (8000, 0.25), R = tone (8000, 0.02);
        auto p = make(); setParam (*p, "thresh", -30.0f);
        auto o = run (*p, L, R);
        const double redL = db (level (L, 8000, from, to)) - db (level (o.L, 8000, from, to));
        const double redR = db (level (R, 8000, from, to)) - db (level (o.R, 8000, from, to));
        CHECK (redL > 10.0 && std::abs (redL - redR) < 0.5);
    }

    // 8. mono track works
    {
        auto sig = tone (8000, 0.25);
        MIDEsserProcessor m;
        juce::AudioProcessor::BusesLayout lay; lay.inputBuses.add (juce::AudioChannelSet::mono()); lay.outputBuses.add (juce::AudioChannelSet::mono());
        CHECK (m.setBusesLayout (lay));
        m.setRateAndBufferSizeDetails (FS, 512);
        setParam (m, "thresh", -30.0f);
        auto o = run (m, sig, sig, true);
        CHECK (db (level (sig, 8000, from, to)) - db (level (o.L, 8000, from, to)) > 10.0);
    }

    // 9. silence stays silent, no NaNs
    {
        std::vector<float> z ((size_t) N, 0.0f);
        auto p = make(); setParam (*p, "thresh", -80.0f);
        auto o = run (*p, z, z);
        bool ok = true; for (float v : o.L) if (! std::isfinite (v) || std::abs (v) > 1.0e-6f) ok = false;
        CHECK (ok);
    }

    // 10. frequency sweep during processing stays finite and bounded
    {
        auto sig = mix (tone (3000, 0.3), tone (9000, 0.3));
        auto p = make(); setParam (*p, "thresh", -40.0f);
        p->prepareToPlay (FS, 512);
        juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m; bool ok = true; float peak = 0;
        for (int blk = 0; blk < 150; ++blk)
        {
            setParam (*p, "freq", blk % 2 ? 2000.0f : 16000.0f);
            for (int i = 0; i < 512; ++i) { const float s = sig[(size_t) ((blk * 512 + i) % N)]; b.setSample (0, i, s); b.setSample (1, i, s); }
            p->processBlock (b, m);
            for (int i = 0; i < 512; ++i) { const float v = b.getSample (0, i); if (! std::isfinite (v)) ok = false; peak = juce::jmax (peak, std::abs (v)); }
        }
        CHECK (ok && peak < 2.0f);
    }

    // 11. factory presets (from the Waves manual) + stepping
    {
        auto p = make();
        CHECK (std::abs (getParam (*p, "freq") - 5506.0f) < 1.0f && getParam (*p, "bandpass") < 0.5f && getParam (*p, "split") > 0.5f);   // default
        p->loadPresetByIndex (1);
        CHECK (std::abs (getParam (*p, "freq") - 4500.0f) < 1.0f && getParam (*p, "bandpass") > 0.5f && p->getPresetName() == "Male Ess");
        p->stepPreset (1);
        CHECK (std::abs (getParam (*p, "freq") - 3385.0f) < 1.0f && p->getPresetName() == "Male Shh");
        p->loadPresetByIndex (3);
        CHECK (std::abs (getParam (*p, "freq") - 6779.0f) < 1.0f);
        p->loadPresetByIndex (4);
        CHECK (std::abs (getParam (*p, "freq") - 5077.0f) < 1.0f);
        p->stepPreset (-1);
        CHECK (p->getPresetName() == "Female Ess");
        p->resetToDefault();
        CHECK (std::abs (getParam (*p, "freq") - 5506.0f) < 1.0f && getParam (*p, "bandpass") < 0.5f);
        CHECK (p->getPresetNames().size() >= 5);
    }

    // 12. A/B compare
    {
        auto p = make();
        setParam (*p, "freq", 3000.0f);
        CHECK (! p->isSetupB());
        p->toggleSetup();
        CHECK (p->isSetupB() && std::abs (getParam (*p, "freq") - 5506.0f) < 1.0f);     // B starts as default
        setParam (*p, "freq", 7000.0f);
        p->toggleSetup();
        CHECK (! p->isSetupB() && std::abs (getParam (*p, "freq") - 3000.0f) < 1.0f);   // A kept its value
        p->copyToOtherSetup();                                                          // A -> B
        p->toggleSetup();
        CHECK (p->isSetupB() && std::abs (getParam (*p, "freq") - 3000.0f) < 1.0f);
    }

    // 13. preset files round trip
    {
        auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("mides_test");
        tmp.deleteRecursively(); tmp.createDirectory();
        auto p = make();
        setParam (*p, "freq", 9100.0f); setParam (*p, "thresh", -27.5f); setParam (*p, "bandpass", 1.0f); setParam (*p, "split", 0.0f);
        CHECK (p->savePresetFile (tmp.getChildFile ("My Ess")).wasOk());
        CHECK (tmp.getChildFile ("My Ess.mdpreset").existsAsFile() && p->getPresetName() == "My Ess");
        auto q = make();
        CHECK (q->loadPresetFile (tmp.getChildFile ("My Ess.mdpreset")).wasOk());
        CHECK (std::abs (getParam (*q, "freq") - 9100.0f) < 1.0f && std::abs (getParam (*q, "thresh") + 27.5f) < 0.05f
               && getParam (*q, "bandpass") > 0.5f && getParam (*q, "split") < 0.5f && q->getPresetName() == "My Ess");
        tmp.getChildFile ("bad.mdpreset").replaceWithText ("nope");
        CHECK (q->loadPresetFile (tmp.getChildFile ("bad.mdpreset")).failed());
        tmp.deleteRecursively();
    }

    // 14. undo / redo of control changes made like the UI does (gesture through a ParameterAttachment)
    {
        auto p = make();
        juce::ParameterAttachment att (*p->apvts.getParameter ("thresh"), [] (float) {}, &p->undoManager);
        att.beginGesture(); att.setValueAsPartOfGesture (-30.0f); att.endGesture();
        for (int i = 0; i < 8; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (50);   // JUCE flushes params to the tree on a timer
        CHECK (std::abs (getParam (*p, "thresh") + 30.0f) < 0.1f);
        CHECK (p->getUndo().canUndo());
        p->getUndo().undo();
        for (int i = 0; i < 4; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        CHECK (std::abs (getParam (*p, "thresh")) < 0.1f);
        CHECK (p->getUndo().canRedo());
        p->getUndo().redo();
        for (int i = 0; i < 4; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        CHECK (std::abs (getParam (*p, "thresh") + 30.0f) < 0.1f);
    }

    // 15. host state round trip incl. both A/B setups and preset names
    {
        auto p = make();
        setParam (*p, "freq", 7777.0f); setParam (*p, "thresh", -42.0f);
        p->loadPresetByIndex (2);                      // Male Shh (3385) on A
        setParam (*p, "thresh", -42.0f);
        p->toggleSetup();                              // B
        setParam (*p, "freq", 12000.0f);
        juce::MemoryBlock st; p->getStateInformation (st);
        auto q = make();
        q->setStateInformation (st.getData(), (int) st.getSize());
        CHECK (q->isSetupB() && std::abs (getParam (*q, "freq") - 12000.0f) < 1.0f);
        q->toggleSetup();
        CHECK (std::abs (getParam (*q, "freq") - 3385.0f) < 1.0f && std::abs (getParam (*q, "thresh") + 42.0f) < 0.1f && q->getPresetName() == "Male Shh");
    }

    // 16. editor constructs (+ optional snapshot)
    {
        auto p = make();
        setParam (*p, "thresh", -43.6f);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        CHECK (ed != nullptr && ed->getWidth() == 520);
        if (auto* path = std::getenv ("MIDESSER_SNAPSHOT"))
        {
            // drive some sibilance through so the meters show something
            auto sig = mix (tone (200, 0.25), tone (8000, 0.4));
            run (*p, sig, sig);
            for (int i = 0; i < 4; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (40);
            auto img = ed->createComponentSnapshot (ed->getLocalBounds());
            juce::File out (path); out.deleteFile();
            juce::PNGImageFormat png; juce::FileOutputStream os (out); png.writeImageToStream (img, os);
        }
    }

    std::printf ("\n%s (%d failures)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures);
    return failures;
}
