#pragma once
#include <juce_dsp/juce_dsp.h>
#include <cmath>
#include <vector>

class VocalVoice {
public:
    void prepare(double sr, int maxBlockSize, int voiceIdx) {
        sampleRate = static_cast<float>(sr);
        index = voiceIdx;

        juce::dsp::ProcessSpec monoSpec { sr, static_cast<juce::uint32>(maxBlockSize), 1 };
        formantShelf.prepare(monoSpec);
        formantPeak.prepare(monoSpec);
        robotBandpass.prepare(monoSpec);

        delayLine.prepare(monoSpec);
        delayLine.setMaximumDelayInSamples(static_cast<int>(sr * 1.0));

        reverb.setSampleRate(sr);
        reset();
    }

    void reset() {
        formantShelf.reset();
        formantPeak.reset();
        robotBandpass.reset();
        delayLine.reset();
        reverb.reset();
        phase = static_cast<float>(index) * 0.166f;
        vibPhase = static_cast<float>(index) * 1.047f;
        robotPhase = 0.0f;
        smoothedRatio = 1.0f;
        env = 0.0f;
        delayLP = 0.0f;
    }

    void updateBlock(float targetRatio, float realism, float reverbSize, float reverbMix, float robotHz) {
        if (targetRatio > 1.02f) {
            float up = juce::jlimit(0.0f, 1.0f, (targetRatio - 1.0f) / 1.5f);
            formantShelf.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowShelf(
                sampleRate, 320.0f, 0.75f, juce::Decibels::decibelsToGain(up * 5.0f * realism));
            formantPeak.coefficients = juce::dsp::IIR::Coefficients<float>::makePeakFilter(
                sampleRate, 3400.0f, 1.1f, juce::Decibels::decibelsToGain(-up * 4.5f * realism));
        } else if (targetRatio < 0.98f) {
            float dn = juce::jlimit(0.0f, 1.0f, (1.0f - targetRatio) / 0.65f);
            formantShelf.coefficients = juce::dsp::IIR::Coefficients<float>::makeLowShelf(
                sampleRate, 135.0f, 0.75f, juce::Decibels::decibelsToGain(-dn * 5.5f * realism));
            formantPeak.coefficients = juce::dsp::IIR::Coefficients<float>::makePeakFilter(
                sampleRate, 1350.0f, 0.95f, juce::Decibels::decibelsToGain(dn * 5.0f * realism));
        }

        robotBandpass.coefficients = juce::dsp::IIR::Coefficients<float>::makeBandPass(
            sampleRate, juce::jlimit(180.0f, 2600.0f, robotHz * 2.0f), 2.4f);

        juce::Reverb::Parameters rp;
        rp.roomSize = juce::jlimit(0.05f, 0.98f, reverbSize);
        rp.damping = 0.35f + (1.0f - reverbSize) * 0.45f;
        rp.wetLevel = reverbMix;
        rp.dryLevel = 1.0f - reverbMix * 0.35f;
        rp.width = 1.0f;
        rp.freezeMode = 0.0f;
        reverb.setParameters(rp);
    }

    void processSample(const std::vector<float>& ringBuf, int ringWriteIdx, int ringMask,
                       float targetRatio, bool zeroLatency, float humanize, float robotize,
                       float robotHz, float delayMs, float delayMix, float delayFb,
                       float level, float panNorm, float& outL, float& outR) {
        smoothedRatio += (targetRatio - smoothedRatio) * 0.0025f;

        float humEff = humanize * (1.0f - robotize * 0.88f);
        vibPhase += (4.35f + index * 0.37f) / sampleRate;
        if (vibPhase >= 1.0f) vibPhase -= 1.0f;
        float vib = std::sin(vibPhase * juce::MathConstants<float>::twoPi);
        float effRatio = juce::jlimit(0.25f, 4.0f, smoothedRatio * (1.0f + vib * 0.0055f * humEff));

        float winSamples = zeroLatency ? (0.0135f * sampleRate) : (0.042f * sampleRate);
        float baseDelay = zeroLatency
            ? (index * 0.0005f * sampleRate * humEff)
            : (512.0f + index * 0.0038f * sampleRate * humEff);

        phase += (1.0f - effRatio) / winSamples;
        phase -= std::floor(phase);
        float phaseB = phase + 0.5f;
        if (phaseB >= 1.0f) phaseB -= 1.0f;

        float wA = 0.5f * (1.0f - std::cos(juce::MathConstants<float>::twoPi * phase));
        float sA = readCubic(ringBuf, ringWriteIdx, ringMask, baseDelay + phase * winSamples);
        float sB = readCubic(ringBuf, ringWriteIdx, ringMask, baseDelay + phaseB * winSamples);
        float voice = sA * wA + sB * (1.0f - wA);

        voice = formantPeak.processSample(formantShelf.processSample(voice));
        env += (std::abs(voice) - env) * (std::abs(voice) > env ? 0.02f : 0.0015f);

        if (robotize > 0.01f) {
            robotPhase += robotHz / sampleRate;
            if (robotPhase >= 1.0f) robotPhase -= 1.0f;
            float carrier = std::tanh(std::sin(robotPhase * juce::MathConstants<float>::twoPi) * 1.4f
                          + std::sin(robotPhase * juce::MathConstants<float>::twoPi * 2.0f) * 0.7f);
            float rob = robotBandpass.processSample(carrier * env * 2.1f + voice * 0.55f);
            voice = juce::jmap(robotize * 0.82f, voice, std::tanh(rob * 1.25f));
        }

        float dlySamp = juce::jlimit(1.0f, sampleRate * 0.95f, delayMs * 0.001f * sampleRate);
        float dlyRead = delayLine.popSample(0, dlySamp, true);
        delayLP += (dlyRead - delayLP) * 0.35f;
        delayLine.pushSample(0, voice + delayLP * juce::jlimit(0.0f, 0.85f, delayFb));
        float postDly = voice + delayLP * delayMix * 0.9f;

        float pAngle = juce::jlimit(0.0f, 1.0f, panNorm) * juce::MathConstants<float>::halfPi;
        float dryL = postDly * std::cos(pAngle);
        float dryR = postDly * std::sin(pAngle);
        reverb.processStereo(&dryL, &dryR, 1);

        outL += dryL * level;
        outR += dryR * level;
    }

private:
    static float readCubic(const std::vector<float>& buf, int wIdx, int mask, float dly) {
        float pos = static_cast<float>(wIdx) - dly;
        int i0 = static_cast<int>(std::floor(pos));
        float f = pos - static_cast<float>(i0);
        unsigned int m = static_cast<unsigned int>(mask);
        float y0 = buf[static_cast<unsigned int>(i0 - 1) & m];
        float y1 = buf[static_cast<unsigned int>(i0) & m];
        float y2 = buf[static_cast<unsigned int>(i0 + 1) & m];
        float y3 = buf[static_cast<unsigned int>(i0 + 2) & m];
        float c1 = 0.5f * (y2 - y0);
        float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }

    int index = 0;
    float sampleRate = 44100.0f, phase = 0.0f, vibPhase = 0.0f, robotPhase = 0.0f;
    float smoothedRatio = 1.0f, env = 0.0f, delayLP = 0.0f;
    juce::dsp::IIR::Filter<float> formantShelf, formantPeak, robotBandpass;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Lagrange3rd> delayLine;
    juce::Reverb reverb;
};
