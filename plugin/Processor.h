#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <contour/Engine.h>

namespace ids
{
enum SceneParam { threshold, range, shelfFreq, shelfRange, shelfOn, hpFreq, hpSlope, lpFreq, lpSlope, hysteresis, lockout, release, numSceneParams };
}

struct NoteValue
{
    juce::String name; int num = 1, den = 16; // fraction of a whole note
    double quarters() const { return 4.0 * num / den; }
};
const std::vector<NoteValue>& noteValues(); // 7 straight, 7 dotted, 7 triplet

struct BankState
{
    contour::BankCurves curves; std::array<juce::String, contour::kNumSlots> slotNames;
    juce::String name { "Default" }; bool dirty = false;
};

struct Layout
{
    bool advanced = false; int tab = 0; int width = 1152; int grid = 3; bool snap = false; double zoomMs = 500, scrollMs = 0; float waveDb = 0;
};

class ContourProcessor final : public juce::AudioProcessor
{
public:
    ContourProcessor();

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    void reset() override { resetRequest.store (true); }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Contour Drum Gate"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypass; }
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // Host automation point with its offset inside the next block (VST3 wrapper, audio thread).
    void timedParameter (juce::AudioProcessorParameter&, int offset, float value);

    // ---- message thread editing API
    BankState bankCopy() const;
    contour::Curve curve (int slot, bool shelf) const;
    void setCurve (int slot, bool shelf, const contour::Curve&);
    void setSlotName (int slot, const juce::String&);
    juce::RangedAudioParameter& sceneParam (int slot, ids::SceneParam p) const { return *scene[(size_t) slot][(size_t) p]; }
    contour::SceneSettings sceneSettings (int slot) const;
    std::array<contour::Scalars, contour::kNumSlots> sceneScalars() const;
    int activeSlot() const { return slot->getIndex(); }
    void recall (int slotIndex);

    void beginEdit();                 // nested calls form one undo step
    void endEdit();
    bool canUndo() const { return undoPos > 0; }
    bool canRedo() const { return undoPos < (int) history.size(); }
    void undo(); void redo();

    void copySlot (int); bool pasteSlot (int); bool hasClipboard() const { return clipboard.isValid(); } void resetSlot (int); void loadStudioSnare (int);

    void newBank();
    juce::Result saveBank (const juce::File&);       // Save as / export
    juce::Result loadBank (const juce::File&);
    static juce::File bankFolder();
    juce::ValueTree bankToTree() const;
    static juce::Result validateBank (const juce::ValueTree&);
    juce::Result applyBank (const juce::ValueTree&);

    contour::Monitor monitor() const { return (contour::Monitor) monitorMode.load(); }
    void setMonitor (contour::Monitor m) { monitorMode.store ((int) m); }
    bool externalKeyMissing() const { return keySource->getIndex() == 1 && ! keyPresent.load(); }
    bool externalKeySilent() const { return keySource->getIndex() == 1 && keyPresent.load() && keySilent.load(); }
    bool audioRunning() const { return juce::Time::getMillisecondCounter() - lastBlock.load() < 250; }
    double hostBpm() const { return bpm.load(); }
    bool hostTempoValid() const { return tempoValid.load(); }
    double rate() const { return fs.load(); }

    contour::Engine engine;
    Layout layout;
    juce::AudioParameterChoice *slot, *transMode, *transDiv, *lookahead, *oversampling, *keySource;
    juce::AudioParameterInt* transMs;
    juce::AudioParameterFloat* master;
    juce::AudioParameterBool* bypass;

private:
    struct Snapshot { std::vector<float> params; BankState bank; };
    struct Change { Snapshot before, after; };
    Snapshot snapshot() const;
    void restore (const Snapshot& from, const Snapshot& to);
    void publish();
    static void setParam (juce::AudioProcessorParameter&, float normalised);
    bool isUndoable (const juce::AudioProcessorParameter*) const;
    juce::ValueTree slotToTree (int) const;

    std::array<std::array<juce::RangedAudioParameter*, ids::numSceneParams>, contour::kNumSlots> scene {};
    mutable juce::CriticalSection bankLock; // never taken on the audio thread
    BankState bank; std::array<uint32_t, contour::kNumSlots> revisions {};
    std::vector<Change> history; int undoPos = 0, editDepth = 0; Snapshot editStart;
    juce::ValueTree clipboard;

    std::array<contour::SlotEvent, 64> events; int numEvents = 0; int lastSlot = 0;
    int keySilence = 0;
    std::atomic<int> monitorMode { 0 };
    std::atomic<uint32_t> snapRequest { 0 }, lastBlock { 0 }; uint32_t snapDone = 0;
    std::atomic<bool> keyPresent { false }, keySilent { true }, resetRequest { false }, tempoValid { false };
    std::atomic<double> bpm { 120 }, fs { 48000 }; int meterNum = 4, meterDen = 4;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ContourProcessor)
};
