#include "PluginProcessor.h"
#include <algorithm>
#include <cmath>

namespace {
const int kScaleLen[8] = { 7, 7, 7, 7, 7, 5, 5, 12 };
const int kScales[8][12] = {
    { 0, 2, 4, 5, 7, 9, 11 },
    { 0, 2, 3, 5, 7, 8, 10 },
    { 0, 2, 3, 5, 7, 8, 11 },
    { 0, 2, 3, 5, 7, 9, 10 },
    { 0, 2, 4, 5, 7, 9, 10 },
    { 0, 2, 4, 7, 9 },
    { 0, 3, 5, 7, 10 },
    { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 }
};
}

juce::AudioProcessorValueTreeState::ParameterLayout RealChorusVoicesProcessor::createParameterLayout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    p.push_back(std::make_unique<juce::AudioParameterChoice>("KeyRoot", "Key Root",
        juce::StringArray{ "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" }, 0));
    p.push_back(std::make_unique<juce::AudioParameterChoice>("KeyScale", "Key Scale",
        juce::StringArray{ "Major","Minor","Harmonic Min","Dorian","Mixolydian","Pent Maj","Pent Min","Chromatic" }, 0));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("Humanize", "Humanize", 0.0f, 100.0f, 55.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("Robotize", "Robotize", 0.0f, 100.0f, 0.0f));
    p.push_back(std::make_unique<juce::AudioParameterBool>("ZeroLatency", "Zero Latency", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("Realism", "Realism", 0.0f, 100.0f, 80.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("DelayFeedback", "Delay Feedback", 0.0f, 85.0f, 32.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("DryWet", "Dry / Wet", 0.0f, 100.0f, 55.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("Output", "Output dB", -24.0f, 12.0f, 0.0f));

    const int defInt[6] = { 2, 4, -2, 0, -4, 5 };
    const int defOct[6] = { 0, 0, 0, 1, -1, 0 };
    const float defPan[6] = { -45.0f, 45.0f, -75.0f, 75.0f, -20.0f, 20.0f };
    const float defDly[6] = { 110.0f, 165.0f, 220.0f, 280.0f, 85.0f, 340.0f };

    for (int i = 0; i < kNumVoices; ++i) {
        auto id = "V" + juce::String(i + 1);
        auto nm = "Voice " + juce::String(i + 1) + " ";
        p.push_back(std::make_unique<juce::AudioParameterBool>(id + "On", nm + "On", true));
        p.push_back(std::make_unique<juce::AudioParameterInt>(id + "Interval", nm + "Interval", -7, 7, defInt[i]));
        p.push_back(std::make_unique<juce::AudioParameterInt>(id + "Octave", nm + "Octave", -2, 2, defOct[i]));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(id + "Level", nm + "Level", 0.0f, 100.0f, 75.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(id + "Pan", nm + "Pan", -100.0f, 100.0f, defPan[i]));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(id + "DelayTime", nm + "Delay ms", 15.0f, 750.0f, defDly[i]));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(id + "DelayMix", nm + "Delay Mix", 0.0f, 100.0f, 20.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(id + "ReverbSize", nm + "Rev Size", 0.0f, 100.0f, 45.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(id + "ReverbMix", nm + "Rev Mix", 0.0f, 100.0f, 25.0f));
    }
    return { p.begin(), p.end() };
}

RealChorusVoicesProcessor::RealChorusVoicesProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                      .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PARAMS", createParameterLayout()),
      inputRing(kRingSize, 0.0f),
      pitchRing(kPitchBufSize, 0.0f) {
    for (int m = 0; m < 85; ++m)
        noteHz[m] = 440.0f * std::pow(2.0f, static_cast<float>(m + 24 - 69) / 12.0f);

    pKeyRoot = apvts.getRawParameterValue("KeyRoot");
    pKeyScale = apvts.getRawParameterValue("KeyScale");
    pHumanize = apvts.getRawParameterValue("Humanize");
    pRobotize = apvts.getRawParameterValue("Robotize");
    pZeroLatency = apvts.getRawParameterValue("ZeroLatency");
    pRealism = apvts.getRawParameterValue("Realism");
    pDelayFb = apvts.getRawParameterValue("DelayFeedback");
    pDryWet = apvts.getRawParameterValue("DryWet");
    pOutput = apvts.getRawParameterValue("Output");

    for (int i = 0; i < kNumVoices; ++i) {
        auto id = "V" + juce::String(i + 1);
        vp[i] = {
            apvts.getRawParameterValue(id + "On"),       apvts.getRawParameterValue(id + "Interval"),
            apvts.getRawParameterValue(id + "Octave"),   apvts.getRawParameterValue(id + "Level"),
            apvts.getRawParameterValue(id + "Pan"),      apvts.getRawParameterValue(id + "DelayTime"),
            apvts.getRawParameterValue(id + "DelayMix"), apvts.getRawParameterValue(id + "ReverbSize"),
            apvts.getRawParameterValue(id + "ReverbMix")
        };
    }
}

void RealChorusVoicesProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    currentSampleRate = static_cast<float>(sampleRate);
    std::fill(inputRing.begin(), inputRing.end(), 0.0f);
    std::fill(pitchRing.begin(), pitchRing.end(), 0.0f);
    ringWriteIdx = pitchWriteIdx = pitchStepCounter = 0;

    juce::dsp::ProcessSpec monoSpec { sampleRate, static_cast<juce::uint32>(samplesPerBlock), 1 };
    pitchHP.prepare(monoSpec);
    pitchLP.prepare(monoSpec);
    pitchHP.coefficients = juce::dsp::IIR::Coefficients<float>::makeHighPass(sampleRate, 85.0f);
    pitchLP.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass(sampleRate, 920.0f);

    dryDelayL.prepare(monoSpec); dryDelayR.prepare(monoSpec);
    dryDelayL.setMaximumDelayInSamples(2048); dryDelayR.setMaximumDelayInSamples(2048);

    for (int i = 0; i < kNumVoices; ++i) voices[i].prepare(sampleRate, samplesPerBlock, i);
}

void RealChorusVoicesProcessor::releaseResources() {}

float RealChorusVoicesProcessor::hzToMidiFloat(float freq) const {
    if (freq <= noteHz[0]) return 24.0f;
    if (freq >= noteHz[84]) return 108.0f;
    for (int i = 0; i < 84; ++i) {
        if (freq >= noteHz[i] && freq <= noteHz[i + 1])
            return static_cast<float>(24 + i) + (freq - noteHz[i]) / (noteHz[i + 1] - noteHz[i] + 1e-4f);
    }
    return 60.0f;
}

void RealChorusVoicesProcessor::detectPitch() {
    constexpr int win = 512;
    float energy = 0.0f;
    for (int k = 0; k < win; ++k) {
        float s = pitchRing[static_cast<unsigned int>(pitchWriteIdx - 1 - k) & static_cast<unsigned int>(kPitchMask)];
        energy += s * s;
    }
    if (energy / win < 0.00004f) { hasPitch = false; return; }

    int minLag = std::max(20, static_cast<int>(currentSampleRate / 880.0f));
    int maxLag = std::min(1000, static_cast<int>(currentSampleRate / 72.0f));
    int bestLag = minLag;
    float bestDiff = 1e9f;

    for (int lag = minLag; lag <= maxLag; lag += 2) {
        float diff = 0.0f, norm = 0.0f;
        for (int k = 0; k < win; k += 2) {
            float a = pitchRing[static_cast<unsigned int>(pitchWriteIdx - 1 - k) & static_cast<unsigned int>(kPitchMask)];
            float b = pitchRing[static_cast<unsigned int>(pitchWriteIdx - 1 - k - lag) & static_cast<unsigned int>(kPitchMask)];
            diff += (a - b) * (a - b);
            norm += a * a + b * b;
        }
        float ndf = diff / (norm + 1e-4f);
        if (ndf < bestDiff) { bestDiff = ndf; bestLag = lag; }
    }

    float conf = juce::jlimit(0.0f, 1.0f, 1.0f - bestDiff * 1.4f);
    if (conf > 0.48f) {
        float freq = juce::jlimit(65.0f, 1000.0f, currentSampleRate / static_cast<float>(bestLag));
        float nextMidi = hzToMidiFloat(freq);
        detectedMidiFloat = hasPitch ? juce::jmap(0.45f, detectedMidiFloat, nextMidi) : nextMidi;
        hasPitch = true;
    } else {
        hasPitch = false;
    }
}

int RealChorusVoicesProcessor::quantizeMidiToScale(float midi, int root, int scaleIdx) const {
    int sIdx = juce::jlimit(0, 7, scaleIdx);
    int len = kScaleLen[sIdx];
    int rounded = static_cast<int>(std::round(midi));
    int bestNote = rounded, bestDist = 999;
    for (int oct = 1; oct <= 8; ++oct) {
        for (int d = 0; d < len; ++d) {
            int cand = oct * 12 + root + kScales[sIdx][d];
            int dist = std::abs(cand - rounded);
            if (dist < bestDist) { bestDist = dist; bestNote = cand; }
        }
    }
    return bestNote;
}

float RealChorusVoicesProcessor::computeDiatonicTargetMidi(int baseMidi, int root, int scaleIdx, int interval, int octOff) const {
    int sIdx = juce::jlimit(0, 7, scaleIdx);
    int len = kScaleLen[sIdx];
    int bestOct = 4, bestDeg = 0, bestDist = 999;
    for (int oct = 0; oct <= 9; ++oct) {
        for (int d = 0; d < len; ++d) {
            int note = oct * 12 + root + kScales[sIdx][d];
            int dist = std::abs(note - baseMidi);
            if (dist < bestDist) { bestDist = dist; bestOct = oct; bestDeg = d; }
        }
    }
    int totalDeg = bestDeg + interval;
    int octShift = octOff;
    while (totalDeg < 0) { totalDeg += len; octShift -= 1; }
    while (totalDeg >= len) { totalDeg -= len; octShift += 1; }
    return juce::jlimit(24.0f, 108.0f, static_cast<float>((bestOct + octShift) * 12 + root + kScales[sIdx][totalDeg]));
}

void RealChorusVoicesProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    const int frames = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2) return;

    int keyRoot = static_cast<int>(pKeyRoot->load());
    int keyScale = static_cast<int>(pKeyScale->load());
    bool zeroLat = pZeroLatency->load() >= 0.5f;
    float humanize = pHumanize->load() * 0.01f;
    float robotize = pRobotize->load() * 0.01f;
    float realism = pRealism->load() * 0.01f;
    float delayFb = pDelayFb->load() * 0.01f;
    float dryWet = pDryWet->load() * 0.01f;
    float outGain = juce::Decibels::decibelsToGain(pOutput->load());

    setLatencySamples(zeroLat ? 0 : kHqLatency);

    int baseMidi = hasPitch ? quantizeMidiToScale(detectedMidiFloat, keyRoot, keyScale) : (60 + keyRoot);
    float refMidi = hasPitch ? juce::jmap(robotize, detectedMidiFloat, static_cast<float>(baseMidi)) : static_cast<float>(baseMidi);

    std::array<float, kNumVoices> vRatio{}, vRobHz{};
    for (int v = 0; v < kNumVoices; ++v) {
        float tMidi = computeDiatonicTargetMidi(baseMidi, keyRoot, keyScale,
            static_cast<int>(vp[v].interval->load()), static_cast<int>(vp[v].octave->load()));
        vRatio[v] = juce::jlimit(0.25f, 4.0f, std::pow(2.0f, (tMidi - refMidi) / 12.0f));
        vRobHz[v] = noteHz[juce::jlimit(24, 108, static_cast<int>(tMidi)) - 24];
        voices[v].updateBlock(vRatio[v], realism, vp[v].revSize->load() * 0.01f, vp[v].revMix->load() * 0.01f, vRobHz[v]);
    }

    auto* chL = buffer.getWritePointer(0);
    auto* chR = buffer.getWritePointer(1);

    for (int i = 0; i < frames; ++i) {
        float inL = chL[i], inR = chR[i];
        float mono = 0.5f * (inL + inR);
        inputRing[ringWriteIdx] = mono;
        ringWriteIdx = (ringWriteIdx + 1) & kRingMask;

        pitchRing[pitchWriteIdx] = pitchLP.processSample(pitchHP.processSample(mono));
        pitchWriteIdx = (pitchWriteIdx + 1) & kPitchMask;
        if (++pitchStepCounter >= 256) { pitchStepCounter = 0; detectPitch(); }

        float dryL = inL, dryR = inR;
        if (!zeroLat) {
            dryDelayL.pushSample(0, inL); dryDelayR.pushSample(0, inR);
            dryL = dryDelayL.popSample(0, kHqLatency, true);
            dryR = dryDelayR.popSample(0, kHqLatency, true);
        }

        float wetL = 0.0f, wetR = 0.0f;
        for (int v = 0; v < kNumVoices; ++v) {
            if (vp[v].on->load() < 0.5f) continue;
            voices[v].processSample(inputRing, ringWriteIdx, kRingMask, vRatio[v], zeroLat,
                humanize, robotize, vRobHz[v], vp[v].dlyTime->load(), vp[v].dlyMix->load() * 0.01f,
                delayFb, vp[v].level->load() * 0.01f, (vp[v].pan->load() + 100.0f) * 0.005f, wetL, wetR);
        }

        float choirL = std::tanh(wetL * 0.58f) * 1.15f;
        float choirR = std::tanh(wetR * 0.58f) * 1.15f;
        chL[i] = juce::jlimit(-1.0f, 1.0f, juce::jmap(dryWet, dryL, dryL * 0.85f + choirL) * outGain);
        chR[i] = juce::jlimit(-1.0f, 1.0f, juce::jmap(dryWet, dryR, dryR * 0.85f + choirR) * outGain);
    }
}

void RealChorusVoicesProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destData);
}

void RealChorusVoicesProcessor::setStateInformation(const void* data, int sizeInBytes) {
    std::unique_ptr<juce::XmlElement> xmlState(getXmlFromBinary(data, sizeInBytes));
    if (xmlState && xmlState->hasTagName(apvts.state.getType()))
        apvts.replaceState(juce::ValueTree::fromXml(*xmlState));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new RealChorusVoicesProcessor();
}
