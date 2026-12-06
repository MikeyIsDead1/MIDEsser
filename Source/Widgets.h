#pragma once
#include "Crayon.h"
#include "PluginProcessor.h"

// Header-only widgets for the MIDEsser editor. Everything is drawn wobbly, like MIDDrum.
namespace widgets
{
using namespace crayon;

//==============================================================================
/** toolbar buttons that carry a drawn icon instead of text */
class IconButton : public juce::Button
{
public:
    enum Icon { Undo, Redo, Prev, Next, Menu };
    IconButton (Icon i, juce::Colour c) : juce::Button (""), icon (i), colour (c) {}

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto r = getLocalBounds().toFloat().reduced (2.0f);
        auto box = wobblyRect (r, seedOf (this), 1.3f);
        const float alpha = isEnabled() ? 1.0f : 0.4f;
        g.setColour ((down ? colour.darker (0.2f) : highlighted ? colour.brighter (0.15f) : colour).withAlpha (alpha));
        g.fillPath (box);
        scribble (g, box, ink.withAlpha (alpha), 2.2f);

        const P c = r.getCentre();
        const float s = juce::jmin (r.getWidth(), r.getHeight()) * 0.28f;
        juce::Path ic;
        auto head = [&ic] (P tip, float dx, float s2)   // arrow head pointing in direction dx
        {
            ic.startNewSubPath (tip.x - dx * s2 * 0.9f, tip.y - s2 * 0.8f);
            ic.lineTo (tip);
            ic.lineTo (tip.x - dx * s2 * 0.9f, tip.y + s2 * 0.8f);
        };

        switch (icon)
        {
            case Prev: ic.startNewSubPath (c.x + s, c.y); ic.lineTo (c.x - s, c.y); head ({ c.x - s, c.y }, -1.0f, s); break;
            case Next: ic.startNewSubPath (c.x - s, c.y); ic.lineTo (c.x + s, c.y); head ({ c.x + s, c.y }, 1.0f, s); break;
            case Undo:
            case Redo:
            {
                const float f = icon == Undo ? 1.0f : -1.0f;   // mirror for redo
                ic.startNewSubPath (c.x - f * s, c.y + s * 0.1f);
                ic.quadraticTo (c.x - f * s * 0.2f, c.y - s * 1.4f, c.x + f * s, c.y + s * 0.5f);
                head ({ c.x - f * s, c.y + s * 0.1f }, -f * 1.0f, s * 0.9f);
                break;
            }
            case Menu:
                for (int k = -1; k <= 1; ++k)
                {
                    ic.startNewSubPath (c.x - s, c.y + (float) k * s * 0.7f);
                    ic.lineTo (c.x + s, c.y + (float) k * s * 0.7f);
                }
                break;
        }
        scribble (g, ic, ink.withAlpha (alpha), 2.6f);
    }

private:
    Icon icon;
    juce::Colour colour;
};

//==============================================================================
/** on/off button bound to a bool parameter; the label changes with the value (e.g. Split / Wide) */
class FlipButton : public juce::Component
{
public:
    FlipButton (juce::RangedAudioParameter& p, juce::UndoManager* um, juce::String onText, juce::String offText, juce::Colour col)
        : onT (std::move (onText)), offT (std::move (offText)), colour (col),
          att (p, [this] (float v) { value = v > 0.5f; repaint(); }, um)
    {
        att.sendInitialUpdate();
    }

    void paint (juce::Graphics& g) override
    {
        auto box = wobblyRect (getLocalBounds().toFloat().reduced (3.0f), seedOf (this), 1.5f);
        g.setColour (colour.withAlpha (hover ? 0.95f : 0.8f));
        g.fillPath (box);
        scribble (g, box, ink, 2.6f);
        g.setColour (ink);
        g.setFont (font (18.0f));
        g.drawText (value ? onT : offT, getLocalBounds(), juce::Justification::centred, false);
    }
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override  { hover = false; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (contains (e.getPosition())) att.setValueAsCompleteGesture (value ? 0.0f : 1.0f);
    }

private:
    juce::String onT, offT;
    juce::Colour colour;
    bool value = false, hover = false;
    juce::ParameterAttachment att;
};

/** radio-style button: lit when the bool parameter equals litWhen (Monitor: Audio / S Chain) */
class ChoiceButton : public juce::Component
{
public:
    ChoiceButton (juce::RangedAudioParameter& p, juce::UndoManager* um, bool litWhenValue, juce::String text, juce::Colour litColour)
        : lit (litWhenValue), label (std::move (text)), colour (litColour),
          att (p, [this] (float v) { on = (v > 0.5f) == lit; repaint(); }, um)
    {
        att.sendInitialUpdate();
    }

    bool isLit() const { return on; }

    void paint (juce::Graphics& g) override
    {
        auto box = wobblyRect (getLocalBounds().toFloat().reduced (3.0f), seedOf (this), 1.5f);
        g.setColour (on ? colour : (hover ? paper.darker (0.08f) : paper.darker (0.16f)));
        g.fillPath (box);
        scribble (g, box, ink, 2.6f);
        g.setColour (ink.withAlpha (on ? 1.0f : 0.7f));
        g.setFont (font (18.0f));
        g.drawText (label, getLocalBounds(), juce::Justification::centred, false);
    }
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override  { hover = false; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (contains (e.getPosition()) && ! on) att.setValueAsCompleteGesture (lit ? 1.0f : 0.0f);
    }

private:
    bool lit, on = false, hover = false;
    juce::String label;
    juce::Colour colour;
    juce::ParameterAttachment att;
};

/** SideChain filter type: shows the filter curve (high-pass or band-pass) and a drop-down arrow */
class FilterButton : public juce::Component, public juce::SettableTooltipClient
{
public:
    FilterButton (juce::RangedAudioParameter& p, juce::UndoManager* um)
        : att (p, [this] (float v) { bandpass = v > 0.5f; repaint(); }, um)
    {
        att.sendInitialUpdate();
        setTooltip ("SideChain filter: HighPass looks at everything above Freq, BandPass at a narrow band around it");
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (3.0f);
        auto box = wobblyRect (r, seedOf (this), 1.5f);
        g.setColour (juce::Colour (0xffc9f0b0).withAlpha (hover ? 0.95f : 0.8f));
        g.fillPath (box);
        scribble (g, box, ink, 2.6f);

        // curve
        const float x0 = r.getX() + 14.0f, x1 = r.getRight() - 44.0f, yTop = r.getY() + 9.0f, yBot = r.getBottom() - 9.0f;
        juce::Path c;
        if (bandpass)
        {
            c.startNewSubPath (x0, yBot);
            c.lineTo (x0 + (x1 - x0) * 0.25f, yBot);
            c.quadraticTo (x0 + (x1 - x0) * 0.5f, yTop - 8.0f, x0 + (x1 - x0) * 0.75f, yBot);
            c.lineTo (x1, yBot);
        }
        else
        {
            c.startNewSubPath (x0, yBot);
            c.lineTo (x0 + (x1 - x0) * 0.35f, yBot);
            c.quadraticTo (x0 + (x1 - x0) * 0.55f, yTop, x0 + (x1 - x0) * 0.7f, yTop);
            c.lineTo (x1, yTop);
        }
        scribble (g, c, ink, 3.0f);

        // little drop-down triangle
        juce::Path t;
        const float tx = r.getRight() - 22.0f, ty = r.getCentreY();
        t.addTriangle (tx - 7.0f, ty - 4.0f, tx + 7.0f, ty - 4.0f, tx, ty + 6.0f);
        g.setColour (ink);
        g.fillPath (t);
    }
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override  { hover = false; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (contains (e.getPosition())) att.setValueAsCompleteGesture (bandpass ? 0.0f : 1.0f);
    }

private:
    bool bandpass = false, hover = false;
    juce::ParameterAttachment att;
};

//==============================================================================
/** The frequency "value window": drag up/down, mouse wheel, or double-click and type (e.g. 6500 or 6.5k). */
class ValueWindow : public juce::Component
{
public:
    ValueWindow (juce::RangedAudioParameter& p, juce::UndoManager* um)
        : param (p), att (p, [this] (float v) { value = v; repaint(); }, um)
    {
        att.sendInitialUpdate();
        editor.setJustification (juce::Justification::centred);
        editor.setFont (font (20.0f));
        editor.setColour (juce::TextEditor::backgroundColourId, paper);
        editor.setColour (juce::TextEditor::textColourId, ink);
        editor.setColour (juce::TextEditor::outlineColourId, ink);
        editor.setColour (juce::TextEditor::focusedOutlineColourId, ink);
        editor.onReturnKey = [this] { commit(); };
        editor.onEscapeKey = [this] { editor.setVisible (false); };
        editor.onFocusLost = [this] { editor.setVisible (false); };
        addChildComponent (editor);
    }

    void resized() override { editor.setBounds (getLocalBounds().reduced (4)); }

    void paint (juce::Graphics& g) override
    {
        auto box = wobblyRect (getLocalBounds().toFloat().reduced (3.0f), seedOf (this), 1.5f);
        g.setColour (paper.brighter (0.4f));
        g.fillPath (box);
        scribble (g, box, ink, 2.6f);
        g.setColour (ink);
        g.setFont (font (22.0f));
        g.drawText (juce::String ((int) std::round (value)), getLocalBounds(), juce::Justification::centred, false);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragStartNorm = param.convertTo0to1 (value);
        lastY = e.y;
        att.beginGesture();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const float sensitivity = e.mods.isShiftDown() ? 1500.0f : 300.0f;   // pixels for the full range
        const float norm = juce::jlimit (0.0f, 1.0f, dragStartNorm + (float) (e.getMouseDownY() - e.y) / sensitivity);
        att.setValueAsPartOfGesture (param.convertFrom0to1 (norm));
        lastY = e.y;
    }
    void mouseUp (const juce::MouseEvent&) override { att.endGesture(); }
    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        editor.setText (juce::String ((int) std::round (value)), false);
        editor.setVisible (true);
        editor.grabKeyboardFocus();
        editor.selectAll();
    }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        const float norm = juce::jlimit (0.0f, 1.0f, param.convertTo0to1 (value) + w.deltaY * 0.05f);
        att.setValueAsCompleteGesture (param.convertFrom0to1 (norm));
    }

private:
    void commit()
    {
        auto text = editor.getText().trim().toLowerCase();
        float v = text.getFloatValue();
        if (text.contains ("k")) v *= 1000.0f;
        if (v > 0.0f) att.setValueAsCompleteGesture (juce::jlimit (mides::kFreqMin, mides::kFreqMax, v));
        editor.setVisible (false);
    }

    juce::RangedAudioParameter& param;
    float value = mides::kFreqDefault, dragStartNorm = 0.0f;
    int lastY = 0;
    juce::TextEditor editor;
    juce::ParameterAttachment att;
};

//==============================================================================
/** The Threshold slider: 0 dB at the top, -80 dB at the bottom, with a value tag pointing at the energy meter. */
class ThresholdSlider : public juce::Component
{
public:
    static constexpr float margin = 14.0f;

    ThresholdSlider (juce::RangedAudioParameter& p, juce::UndoManager* um)
        : param (p), att (p, [this] (float v) { value = v; repaint(); }, um)
    {
        att.sendInitialUpdate();
    }

    void paint (juce::Graphics& g) override
    {
        const float trackX = 14.0f;
        const float top = margin, bottom = (float) getHeight() - margin;

        // track + ticks every 10 dB
        scribble (g, wobblyLine ({ trackX, top }, { trackX, bottom }, seedOf (this), 1.2f), ink.withAlpha (0.55f), 3.0f);
        for (int db = 0; db >= -80; db -= 10)
        {
            const float y = yFor ((float) db);
            g.setColour (ink.withAlpha (0.5f));
            g.drawLine (trackX - 6.0f, y, trackX + 6.0f, y, 1.5f);
        }

        // thumb: a tag with the value, pointing right
        const float y = yFor (value);
        const auto tag = juce::Rectangle<float> (2.0f, y - 14.0f, 54.0f, 28.0f);
        juce::Path tagPath = wobblyRect (tag, seedOf (this) + 5, 1.2f);
        juce::Path arrow;
        arrow.addTriangle (tag.getRight(), y - 12.0f, tag.getRight() + 14.0f, y, tag.getRight(), y + 12.0f);

        g.setColour ((dragging ? juce::Colour (0xffffd966) : juce::Colour (0xffffe9a3)));
        g.fillPath (tagPath);
        g.fillPath (arrow);
        scribble (g, tagPath, ink, 2.4f);
        scribble (g, arrow, ink, 2.4f);

        g.setColour (ink);
        g.setFont (font (16.0f));
        g.drawText (juce::String (value, 1), tag.toNearestInt(), juce::Justification::centred, false);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragging = true;
        att.beginGesture();
        att.setValueAsPartOfGesture (valueFor ((float) e.y));
        repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override { att.setValueAsPartOfGesture (valueFor ((float) e.y)); }
    void mouseUp (const juce::MouseEvent&) override { dragging = false; att.endGesture(); repaint(); }
    void mouseDoubleClick (const juce::MouseEvent&) override { att.setValueAsCompleteGesture (0.0f); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        const float step = e.mods.isShiftDown() ? 0.1f : 1.0f;
        att.setValueAsCompleteGesture (juce::jlimit (mides::kThreshMin, 0.0f, value + (w.deltaY > 0 ? step : -step)));
    }

private:
    float yFor (float db) const { return margin + (-db / 80.0f) * ((float) getHeight() - 2.0f * margin); }
    float valueFor (float y) const
    {
        const float f = (y - margin) / ((float) getHeight() - 2.0f * margin);
        return juce::jlimit (mides::kThreshMin, 0.0f, std::round (-f * 80.0f * 10.0f) / 10.0f);
    }

    juce::RangedAudioParameter& param;
    float value = 0.0f;
    bool dragging = false;
    juce::ParameterAttachment att;
};

//==============================================================================
/** Crayon bar meter with a printed scale. Energy / Output fill from the bottom, Atten hangs from the top. */
class MeterBar : public juce::Component
{
public:
    enum Kind { Energy, Atten, Output };
    explicit MeterBar (Kind k, juce::Colour c) : kind (k), colour (c) {}

    /** level = the bar; marker = the little peak-hold line that lingers and then falls */
    void setLevels (float newLevel, float newMarker)
    {
        if (std::abs (newLevel - level) > 0.05f || std::abs (newMarker - marker) > 0.05f)
        {
            level = newLevel;
            marker = newMarker;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto bar = juce::Rectangle<float> (0.0f, 0.0f, 30.0f, (float) getHeight()).reduced (1.0f);

        auto frame = wobblyRect (bar, seedOf (this), 1.2f);
        g.setColour (paper.darker (0.1f));
        g.fillPath (frame);

        const bool fromTop = kind == Atten;
        auto fracOf = [this] (float v)
        {
            switch (kind)
            {
                case Energy: return juce::jlimit (0.0f, 1.0f, (v + 80.0f) / 80.0f);
                case Output: return juce::jlimit (0.0f, 1.0f, (v + 30.0f) / 30.0f);
                case Atten:  return juce::jlimit (0.0f, 1.0f, v / 24.0f);
            }
            return 0.0f;
        };

        // fill (Output changes colour towards the top: green -> yellow above -12 dB -> red above -3 dB)
        const float frac = fracOf (level);
        if (frac > 0.001f)
        {
            struct Band { float lo, hi; juce::Colour c; };
            std::vector<Band> bands;
            if (kind == Output)
                bands = { { 0.0f, 0.6f, colour }, { 0.6f, 0.9f, juce::Colour (0xffe8b80c) }, { 0.9f, 1.0f, juce::Colour (0xffe0463c) } };
            else
                bands = { { 0.0f, 1.0f, colour } };

            int k = 0;
            for (auto& band : bands)
            {
                const float hi = juce::jmin (frac, band.hi);
                if (hi <= band.lo) continue;
                const float h0 = bar.getHeight() * band.lo, h1 = bar.getHeight() * hi;
                auto r = fromTop ? juce::Rectangle<float> (bar.getX(), bar.getY() + h0, bar.getWidth(), h1 - h0)
                                 : juce::Rectangle<float> (bar.getX(), bar.getBottom() - h1, bar.getWidth(), h1 - h0);
                auto fp = wobblyRect (r.reduced (1.0f, 0.5f), seedOf (this) + 9 + k, 0.7f);
                g.setColour (band.c.withAlpha (0.55f));
                g.fillPath (fp);
                hatch (g, fp, band.c.darker (0.2f).withAlpha (0.85f), seedOf (this) + 3 + k, 6.0f);
                ++k;
            }
        }
        scribble (g, frame, ink, 2.6f);

        // peak-hold marker
        const float mf = fracOf (marker);
        if (mf > 0.004f)
        {
            const float y = fromTop ? bar.getY() + mf * bar.getHeight() : bar.getBottom() - mf * bar.getHeight();
            const bool hot = kind == Output && marker >= -1.0f;
            scribble (g, wobblyLine ({ bar.getX() - 4.0f, y }, { bar.getRight() + 4.0f, y }, seedOf (this) + 21, 0.6f),
                      hot ? juce::Colour (0xffd8281c) : ink, 3.6f);
        }

        // clip cap
        if (kind == Output && marker >= -0.3f)
        {
            auto cap = wobblyRect ({ bar.getX(), bar.getY() - 1.0f, bar.getWidth(), 9.0f }, seedOf (this) + 33, 0.6f);
            g.setColour (juce::Colour (0xffe0463c));
            g.fillPath (cap);
            scribble (g, cap, ink, 2.0f);
        }

        // scale
        g.setFont (font (14.0f, false));
        auto label = [&] (float frac01, const juce::String& text)
        {
            const float y = bar.getY() + frac01 * bar.getHeight();
            g.setColour (ink.withAlpha (0.6f));
            g.drawLine (bar.getRight() + 1.0f, y, bar.getRight() + 7.0f, y, 1.5f);
            g.setColour (ink);
            g.drawText (text, juce::Rectangle<float> (bar.getRight() + 9.0f, y - 9.0f, 38.0f, 18.0f), juce::Justification::centredLeft, false);
        };
        switch (kind)
        {
            case Energy: for (int db = 0; db <= 80; db += 20) label ((float) db / 80.0f, juce::String (db)); break;
            case Atten:
                for (int db : { 0, 3, 6, 12, 18 }) label ((float) db / 24.0f, db == 0 ? "0" : "-" + juce::String (db));
                label (1.0f, "Inf");
                break;
            case Output: for (int db = 0; db <= 30; db += 6) label ((float) db / 30.0f, db == 0 ? "0" : "-" + juce::String (db)); break;
        }
    }

private:
    Kind kind;
    juce::Colour colour;
    float level = -200.0f, marker = -200.0f;
};

//==============================================================================
/** numeric peak-hold readout; click to reset */
class PeakBox : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void()> onReset;

    void setText (const juce::String& t) { if (t != text) { text = t; repaint(); } }

    void paint (juce::Graphics& g) override
    {
        auto box = wobblyRect (getLocalBounds().toFloat().reduced (2.0f), seedOf (this), 1.2f);
        g.setColour (hover ? paper.brighter (0.5f) : paper.brighter (0.25f));
        g.fillPath (box);
        scribble (g, box, ink, 2.2f);
        g.setColour (ink);
        g.setFont (font (15.0f));
        g.drawText (text, getLocalBounds(), juce::Justification::centred, false);
    }
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override  { hover = false; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override { if (contains (e.getPosition()) && onReset) onReset(); }

private:
    juce::String text;
    bool hover = false;
};

//==============================================================================
/** the preset name bar: shows "A: Default Preset" and opens the preset list when clicked */
class PresetBar : public juce::Component
{
public:
    std::function<void()> onClick;
    void setText (const juce::String& t) { if (t != text) { text = t; repaint(); } }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (3.0f);
        auto box = wobblyRect (r, seedOf (this), 1.4f);
        g.setColour (hover ? paper.brighter (0.5f) : paper.brighter (0.3f));
        g.fillPath (box);
        scribble (g, box, ink, 2.6f);

        g.setColour (ink);
        g.setFont (font (20.0f));
        g.drawText (text, getLocalBounds().reduced (30, 0), juce::Justification::centred, true);

        juce::Path t;
        const float tx = r.getRight() - 20.0f, ty = r.getCentreY();
        t.addTriangle (tx - 8.0f, ty - 5.0f, tx + 8.0f, ty - 5.0f, tx, ty + 6.0f);
        g.fillPath (t);
    }
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override  { hover = false; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override { if (contains (e.getPosition()) && onClick) onClick(); }

private:
    juce::String text;
    bool hover = false;
};
} // namespace widgets
