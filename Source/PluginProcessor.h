#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "VocalVoice.h"
#include <array>
#include <vector>

class RealChorusVoicesProcessor : public juce::AudioProcessor {
public:
    RealChorusVoicesProcessor();
    ~RealChorusVoicesProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override {
        return new juce::GenericAudioProcessorEditor(*this);
    }
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Real Chorus Voices"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    juce::AudioProcessorValueTreeState apvts;

private:
    static constexpr int kNumVoices = 6;
    static constexpr int kRingSize = 16384;
    static constexpr int kRingMask = kRingSize - 1;
    static constexpr int kPitchBufSize = 2048;
    static constexpr int kPitchMask = kPitchBufSize - 1;
    static constexpr int kHqLatency = 512;

    void detectPitch();
    int quantizeMidiToScale(float midi, int root, int scaleIdx) const;
    float computeDiatonicTargetMidi(int baseMidi, int root, int scaleIdx, int interval, int oct) const;
    float hzToMidiFloat(float freq) const;

    std::array<VocalVoice, kNumVoices> voices;
    std::vector<float> inputRing, pitchRing;
    std::array<float, 85> noteHz{};
    int ringWriteIdx = 0, pitchWriteIdx = 0, pitchStepCounter = 0;

    float currentSampleRate = 44100.0f;
    float detectedMidiFloat = 60.0f;
    bool hasPitch = false;

    juce::dsp::IIR::Filter<float> pitchHP, pitchLP;
    juce::dsp::DelayLine<float> dryDelayL { 2048 }, dryDelayR { 2048 };

    std::atomic<float>* pKeyRoot = nullptr;
    std::atomic<float>* pKeyScale = nullptr;
    std::atomic<float>* pHumanize = nullptr;
    std::atomic<float>* pRobotize = nullptr;
    std::atomic<float>* pZeroLatency = nullptr;
    std::atomic<float>* pRealism = nullptr;
    std::atomic<float>* pDelayFb = nullptr;
    std::atomic<float>* pDryWet = nullptr;
    std::atomic<float>* pOutput = nullptr;

    struct VoiceParams {
        std::atomic<float> *on, *interval, *octave, *level, *pan, *dlyTime, *dlyMix, *revSize, *revMix;
    };
    std::array<VoiceParams, kNumVoices> vp{};
};
