#pragma once
#include "Analysis.h"
#include "Widgets.h"

class ContourEditor;

// Everything drawn in one frame comes from this: DSP weights plus the current bank.
struct ViewState
{
    contour::Telemetry tele; contour::Weights weights {}; BankState bank;
    std::array<contour::Scalars, contour::kNumSlots> scalars; contour::Scalars mixed {};
    bool morphing = false, live = false; int slot = 0; double bpm = 120;
    double gateDbAt (double ms) const { return contour::ampToDb (contour::gateAmpAt (bank.curves, scalars, weights, ms)); }
    double shelfDbAt (double ms) const { return contour::shelfDbAt (bank.curves, scalars, weights, ms); }
    double shelfClosureAt (double ms) const;
};

struct GateAxis // screen position (0 top at 0 dB, 1 bottom) of a gate level
{
    static double position (double db);
};

class ScopeView final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit ScopeView (ContourEditor&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override; void mouseDrag (const juce::MouseEvent&) override; void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override; void mouseExit (const juce::MouseEvent&) override; void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void clearSelection() { selectedNode = -1; marked.fill (false); } void deleteSelected(); void deleteAll (bool shelf); void selectAll();
    bool keyPressed (const juce::KeyPress&) override; void focusGained (FocusChangeType) override { repaint(); } void focusLost (FocusChangeType) override { repaint(); }
    juce::String getTooltip() override { return {}; }

    static constexpr float left = 91, right = 1472, top = 43, zero = 110, bottom = 334; // local coordinates, view starts at y = 113
    float xOf (double ms) const; double msAt (float x) const;
    float nodeY (bool shelf, const contour::Node&) const; double closureAtY (bool shelf, float y) const;
    juce::Point<float> nodePoint (bool shelf, int i) const;
    bool shelfSelected = false; int selectedNode = -1; std::array<bool, contour::kMaxNodes> marked {};
    static juce::String offsetLabel (int multiple, int gridIndex, int subdivision = 1);
private:
    struct Hit { int node = -1, segment = -1; bool shelf = false, line = false; };
    enum class Gesture { none, grab, bar, marquee };
    bool isMarked (int i) const { return i == selectedNode || (i >= 0 && marked[(size_t) i]); }
    void addPoint (juce::Point<float>, bool shelf, bool bypassSnap); void showMenu (Hit, juce::Point<float>); juce::Rectangle<float> scrollThumb() const;
    Gesture gesture = Gesture::none; juce::Rectangle<float> marquee;
    Hit hitTestCurves (juce::Point<float>) const;
    void drawGrid (juce::Graphics&); void drawWaveform (juce::Graphics&); void drawCurve (juce::Graphics&, bool shelf); void drawReadout (juce::Graphics&);
    float curveY (bool shelf, double ms) const; contour::Curve current (bool shelf) const; void commit (bool shelf, const contour::Curve&);
    double snapped (double ms, bool bypassSnap) const; void editNodeText();
    ContourEditor& ed; Hit drag, hover; bool editing = false; contour::Curve dragCurve; juce::Point<float> last, pos; int editSlot = 0;
    std::unique_ptr<juce::TextEditor> entry;
};

class EqView final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit EqView (ContourEditor&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override; void mouseDrag (const juce::MouseEvent&) override; void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override; void mouseDoubleClick (const juce::MouseEvent&) override; bool keyPressed (const juce::KeyPress&) override;
    void focusGained (FocusChangeType) override { repaint(); } void focusLost (FocusChangeType) override { repaint(); }
    static constexpr float left = 28, right = 1455, top = 4, zero = 34, bottom = 251; // view starts at y = 605
    static float xOf (double hz) { return left + (right - left) * (float) (std::log (hz / 20) / std::log (1000.0)); }
    static double hzAt (float x) { return 20 * std::pow (1000.0, juce::jlimit (0.0, 1.0, (double) (x - left) / (right - left))); }
    juce::Point<float> handle (int i) const; // shelf: 0. key: 0 HP, 1 LP
    float pxPerDb() const;
private:
    int handleAt (juce::Point<float>) const; void nudge (int handle, float octaves, float db);
    ContourEditor& ed; juce::RangedAudioParameter& P (ids::SceneParam) const; int dragging = -1, active = 0, dragSlot = 0; float dragScale = 0; juce::Point<float> last; double dragHz = 0, dragDb = 0;
};

class SettingsPanel final : public juce::Component
{
public:
    explicit SettingsPanel (ContourEditor&);
    void paint (juce::Graphics&) override; void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    ValueField hysteresis, lockout, release; PaintButton snap; std::array<std::unique_ptr<PaintButton>, 5> scales; PaintButton close;
private:
    ContourEditor& ed;
};

class ContourEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ContourEditor (ContourProcessor&);
    ~ContourEditor() override;
    void paint (juce::Graphics&) override; void resized() override; bool keyPressed (const juce::KeyPress&) override;

    void layoutFromState(); void setAdvanced (bool); void setTab (int); void setScale (int width); void refresh (bool force = false);
    void setZoom (double ms); void setView (double zoomMs, double scrollMs); void enableKeyEdge (int slot, bool highPass); void setMonitor (contour::Monitor); void toggleFreeze(); void message (const juce::String&, bool warning = true);
    void showBankMenu(); void showGridMenu(); void showDivisionMenu(); void showSlotMenu (int); void showSettings (bool); void showSlopeMenu (bool hp);
    void showChoice (juce::AudioParameterChoice&, juce::Component&); void setChoice (juce::AudioParameterChoice&, int, bool undoable = true);
    void renameSlot (int); juce::RangedAudioParameter& active (ids::SceneParam p) const { return proc.sceneParam (proc.activeSlot(), p); }
    juce::String statusText() const;

    ContourProcessor& proc; theme::LookAndFeel laf; ViewState view; std::unique_ptr<AnalysisThread> analysis;
    std::shared_ptr<const Capture> shownCapture; bool frozen = false; Spectra spectra; float meterDb = 0;

    struct Canvas final : juce::Component { explicit Canvas (ContourEditor& o) : e (o) {} void paint (juce::Graphics&) override; ContourEditor& e; } canvas { *this };
    ScopeView scope { *this }; EqView eq { *this };
    juce::OwnedArray<PaintButton> slots;
    std::unique_ptr<PaintButton> bankButton, modeMs, modeSync, division, undoButton, redoButton, settingsButton, power, gateButton, gridButton, zoomOut, zoomIn, freezeButton, advancedButton,
        shelfEnable, shelfTab, shelfSolo, keyTab, keySolo, internalKey, externalKey, hpLabel, lpLabel, lookaheadButton, oversamplingButton, deltaButton;
    std::unique_ptr<ValueField> threshold, transMs, freq, range, hp, lp, rangeValue;
    std::unique_ptr<ParamSlider> masterSlider, rangeSlider;
    struct ZoomSlider final : juce::Component, juce::SettableTooltipClient
    {
        explicit ZoomSlider (ContourEditor& o) : e (o) { setWantsKeyboardFocus (true); setTitle ("Zoom"); }
        void paint (juce::Graphics&) override; void mouseDown (const juce::MouseEvent& ev) override { last = ev.position.x; } void mouseDrag (const juce::MouseEvent&) override; void mouseDoubleClick (const juce::MouseEvent&) override; bool keyPressed (const juce::KeyPress&) override;
        void focusGained (FocusChangeType) override { repaint(); } void focusLost (FocusChangeType) override { repaint(); }
        juce::String getTooltip() override; std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
        float pos() const; void setPos (float); ContourEditor& e; float last = 0;
    } zoom { *this };
    struct WaveSlider final : juce::Component, juce::SettableTooltipClient // display only: never touches the audio
    {
        explicit WaveSlider (ContourEditor& o) : e (o) { setWantsKeyboardFocus (true); setTitle ("Waveform height"); setMouseCursor (juce::MouseCursor::UpDownResizeCursor); }
        void paint (juce::Graphics&) override; void mouseDown (const juce::MouseEvent& ev) override { last = ev.position.y; } void mouseDrag (const juce::MouseEvent&) override; void mouseDoubleClick (const juce::MouseEvent&) override { set (0); }
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override; bool keyPressed (const juce::KeyPress&) override; void focusGained (FocusChangeType) override { repaint(); } void focusLost (FocusChangeType) override { repaint(); }
        juce::String getTooltip() override; std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override; void set (float db); ContourEditor& e; float last = 0;
    } wave { *this };
    std::unique_ptr<SettingsPanel> settings; std::unique_ptr<juce::TextEditor> prompt; std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this, 600 };
private:
    void timerCallback() override; void buildControls(); void layoutControls(); void closePrompt();
    bool applyingLayout = false; friend struct Canvas; juce::String note; bool noteWarning = false; juce::uint32 noteUntil = 0; int lastSlot = -1;
};
