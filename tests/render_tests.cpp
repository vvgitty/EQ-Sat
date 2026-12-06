// SPDX-License-Identifier: AGPL-3.0-or-later
#include "../source/PluginProcessor.hpp"
#include "../source/state/ui_state.hpp"
#include "../source/panel/control_panel/control_panel.hpp"
#include "../source/panel/top_panel/top_panel.hpp"
#include "../source/panel/main_panel.hpp"
#include "../source/state/window_size.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <functional>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <tuple>

namespace {
    constexpr double rate = 48000.0;
    constexpr int length = 96000;
    constexpr int warmup = 12000;

    void require(bool condition, const char* failure) {
        if (!condition) {
            throw std::runtime_error(failure);
        }
    }

    void set(PluginProcessor& p, const juce::String& id, float value) {
        auto* parameter = p.parameters_.getParameter(id);
        require(parameter != nullptr, "unknown parameter");
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
    }

    void band(PluginProcessor& p, size_t i, zldsp::filter::FilterType type, float freq, float gain) {
        const auto suffix = std::to_string(i);
        set(p, zlp::PFilterType::kID + suffix, static_cast<float>(zlp::PFilterType::convertToIdx(type)));
        set(p, zlp::PFreq::kID + suffix, freq);
        set(p, zlp::PGain::kID + suffix, gain);
        set(p, zlp::PFilterStatus::kID + suffix, 2.f);
    }

    float tone(double frequency, int i) {
        return static_cast<float>(std::sin(2.0 * std::numbers::pi * frequency * i / rate));
    }

    using Config = std::function<void(PluginProcessor&)>;
    using Signal = std::function<float(int, int)>;
    using Audio = std::array<std::vector<float>, 2>;

    Audio render(const Config& config, const Signal& signal, int prepared = 128, int block = 128,
                 juce::AudioChannelSet layout = juce::AudioChannelSet::stereo(), int side_channels = 0,
                 bool bypass = false, int* latency = nullptr) {
        const auto aux = side_channels == 2 ? juce::AudioChannelSet::stereo()
            : side_channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::disabled();
        PluginProcessor p;
        auto buses = p.getBusesLayout();
        buses.inputBuses.set(0, layout);
        buses.inputBuses.set(1, aux);
        buses.outputBuses.set(0, layout);
        require(p.setBusesLayout(buses), "failed to set render layout");
        config(p);
        p.prepareToPlay(rate, prepared);
        if (latency != nullptr) {
            *latency = p.getLatencySamples();
        }
        Audio result;
        for (auto& output : result) {
            output.resize(length);
        }
        int channels = layout.size();
        juce::AudioBuffer<float> buffer(channels + side_channels, block);
        juce::MidiBuffer midi;
        for (int pos = 0; pos < length;) {
            const auto count = std::min(block, length - pos);
            buffer.setSize(channels + side_channels, count, false, false, true);
            for (int ch = 0; ch < channels + side_channels; ++ch) {
                for (int i = 0; i < count; ++i) {
                    buffer.setSample(ch, i, signal(ch, pos + i));
                }
            }
            if (bypass) {
                p.processBlockBypassed(buffer, midi);
            } else {
                p.processBlock(buffer, midi);
            }
            for (int ch = 0; ch < channels; ++ch) {
                std::copy_n(buffer.getReadPointer(ch), count, result[static_cast<size_t>(ch)].data() + pos);
            }
            pos += count;
        }
        for (const auto& output : result) {
            require(std::all_of(output.begin(), output.end(), [](float x) { return std::isfinite(x); }),
                    "non-finite render output");
        }
        return result;
    }

    std::complex<double> component(const std::vector<float>& x, double hz, int start = warmup) {
        double re = 0.0, im = 0.0;
        for (int i = start; i < length; ++i) {
            auto phase = 2.0 * std::numbers::pi * hz * i / rate;
            re += x[static_cast<size_t>(i)] * std::cos(phase);
            im += x[static_cast<size_t>(i)] * std::sin(phase);
        }
        return 2.0 * std::complex(re, im) / static_cast<double>(length - start);
    }

    double amplitude(const std::vector<float>& x, double hz) { return std::abs(component(x, hz)); }

    double signalRms(const std::vector<float>& x, int start = warmup) {
        double sum = 0.0;
        for (int i = start; i < length; ++i) {
            sum += static_cast<double>(x[static_cast<size_t>(i)]) * x[static_cast<size_t>(i)];
        }
        return std::sqrt(sum / static_cast<double>(length - start));
    }

    void testBypassAndOversizedMono() {
        int latency = 0;
        constexpr auto impulse = [](int, int i) { return i == 25 ? 0.75f : 0.f; };
        for (int aux : {0, 1, 2}) {
            const auto rendered = render([aux](auto& p) { set(p, zlp::PExtSide::kID, aux > 0 ? 1.f : 0.f); },
                                         impulse, 64, 513, juce::AudioChannelSet::mono(), aux, true, &latency);
            require(latency == 4096, "unexpected default spectral latency");
            float max_error = 0.f;
            for (int i = 0; i < length; ++i) {
                max_error = std::max(max_error, std::abs(rendered[0][static_cast<size_t>(i)] - impulse(0, i - latency)));
            }
            require(max_error < 2e-6f, "mono oversized bypass does not null after latency alignment");
        }
    }

    void testRepeatedPrepare() {
        // Hosts (and Apple's auval) can call prepareToPlay more than once on the same instance.
        // This must not touch a dangling FFT pointer or crash.
        PluginProcessor p;
        auto buses = p.getBusesLayout();
        buses.inputBuses.set(0, juce::AudioChannelSet::stereo());
        buses.inputBuses.set(1, juce::AudioChannelSet::disabled());
        buses.outputBuses.set(0, juce::AudioChannelSet::stereo());
        require(p.setBusesLayout(buses), "failed to set re-prepare layout");
        for (int pass = 0; pass < 3; ++pass) {
            const int block = pass == 1 ? 64 : 128;
            p.prepareToPlay(rate, block);
            juce::AudioBuffer<float> buffer(2, block);
            juce::MidiBuffer midi;
            for (int ch = 0; ch < 2; ++ch) {
                for (int i = 0; i < block; ++i) {
                    buffer.setSample(ch, i, tone(440.0, i));
                }
            }
            p.processBlock(buffer, midi);
            require(std::all_of(buffer.getReadPointer(0), buffer.getReadPointer(0) + block,
                                [](float x) { return std::isfinite(x); }),
                    "repeated prepare produced non-finite output");
        }
    }

    void testLowPassSideColor(const bool live) {
        const auto test_signal = [](int ch, int i) {
            const float side = 0.35f * tone(750.0, i) + 0.2f * tone(6000.0, i);
            return 0.1f * tone(1500.0, i) + (ch == 0 ? side : -side);
        };
        const auto setup = [live](auto& p, float drive) {
            set(p, zlp::PEngineMode::kID, static_cast<float>(live));
            band(p, 0, zldsp::filter::kLowPass, 1200.f, 0.f);
            set(p, "order0", 2.f);
            set(p, "lr_mode0", 4.f);
            set(p, "sat_on0", 1.f);
            set(p, "sat_type0", 1.f);
            set(p, "sat_drive0", drive);
        };
        const auto dry = render([&](auto& p) { setup(p, 0.f); }, test_signal);
        const auto wet = render([&](auto& p) { setup(p, 90.f); }, test_signal);
        double side_difference = 0.0;
        for (int i = warmup; i < length; ++i) {
            const auto j = static_cast<size_t>(i);
            const auto left = wet[0][j] - dry[0][j];
            const auto right = wet[1][j] - dry[1][j];
            require(std::abs(left + right) < 2e-5f, "Side-only saturation changed Mid");
            side_difference += std::abs(left - right);
        }
        require(side_difference / (length - warmup) > 0.01, "Side saturation did not color the passband");
        require(amplitude(wet[0], 6000.0) < 0.002, "low-pass saturation restored stopband content");
    }

    void testHighPassSideColor(const bool live) {
        // Band 1 (high pass): saturation is applied first, then the high-pass — so the added distortion
        // sits in the passband and content below the cutoff must not be reintroduced.
        const auto test_signal = [](int ch, int i) {
            const float side = 0.35f * tone(8000.0, i) + 0.2f * tone(300.0, i);
            return 0.1f * tone(6000.0, i) + (ch == 0 ? side : -side);
        };
        const auto setup = [live](auto& p, float drive) {
            set(p, zlp::PEngineMode::kID, static_cast<float>(live));
            band(p, 0, zldsp::filter::kHighPass, 4000.f, 0.f);
            set(p, "order0", 2.f);
            set(p, "lr_mode0", 4.f);
            set(p, "sat_on0", 1.f);
            set(p, "sat_type0", 1.f);
            set(p, "sat_drive0", drive);
        };
        const auto dry = render([&](auto& p) { setup(p, 0.f); }, test_signal);
        const auto wet = render([&](auto& p) { setup(p, 90.f); }, test_signal);
        double side_difference = 0.0;
        for (int i = warmup; i < length; ++i) {
            const auto j = static_cast<size_t>(i);
            const auto left = wet[0][j] - dry[0][j];
            const auto right = wet[1][j] - dry[1][j];
            require(std::abs(left + right) < 2e-5f, "Side-only saturation changed Mid");
            side_difference += std::abs(left - right);
        }
        require(side_difference / (length - warmup) > 0.01, "Side saturation did not color the passband");
        // Only the saturation's contribution (wet - dry) matters here: the Color must not ADD anything
        // below the cutoff (the removed 300 Hz band must not reappear).
        std::vector<float> color_delta(static_cast<size_t>(length));
        for (int i = 0; i < length; ++i) {
            color_delta[static_cast<size_t>(i)] = wet[0][static_cast<size_t>(i)] - dry[0][static_cast<size_t>(i)];
        }
        require(amplitude(color_delta, 300.0) < 0.002, "high-pass saturation restored stopband content");
    }

    void testColorNoCrossBandBleed() {
        // A colored band must saturate only its own signal: an uncolored neighbour sitting on the
        // same frequency with a large boost must not feed extra drive into the colored band.
        const auto source = [](int, int i) { return 0.1f * tone(1000.0, i); };
        const auto base = [](auto& p) {
            band(p, 0, zldsp::filter::kPeak, 1000.f, 0.f);
            set(p, "sat_on0", 1.f);
            set(p, "sat_drive0", 90.f);
            set(p, "sat_type0", 0.f);
        };
        const auto solo = render(base, source);
        const auto boosted = render([&](auto& p) {
            base(p);
            band(p, 1, zldsp::filter::kPeak, 1000.f, 20.f);
            set(p, "sat_on1", 0.f);
        }, source);
        const auto h_solo = amplitude(solo[0], 2000.0);
        const auto h_boosted = amplitude(boosted[0], 2000.0);
        require(h_solo > 0.001, "colored band produced no measurable harmonic");
        require(h_boosted < 1.5 * h_solo,
                "an uncolored neighbour's boost bled into the colored band's saturation");
    }

    void testColorBoostIndependent() {
        // Drive/Mix alone set the saturation amount: a flat (0 dB) band must color exactly as hard
        // as a heavily boosted band (the band's EQ gain is not folded into the drive).
        const auto source = [](int, int i) { return 0.1f * tone(1000.0, i); };
        const auto setup = [](auto& p, float gain) {
            band(p, 0, zldsp::filter::kPeak, 1000.f, gain);
            set(p, "sat_on0", 1.f);
            set(p, "sat_drive0", 90.f);
            set(p, "sat_type0", 0.f);
        };
        const auto flat = render([&](auto& p) { setup(p, 0.f); }, source);
        const auto boosted = render([&](auto& p) { setup(p, 12.f); }, source);
        const auto h_flat = amplitude(flat[0], 2000.0);
        const auto h_boosted = amplitude(boosted[0], 2000.0);
        require(h_flat > 0.001, "flat band produced no measurable harmonic");
        require(h_boosted < 1.5 * h_flat,
                "a +12 dB boost changed the saturation amount (should be boost-independent)");
    }

    void testSatPreGain() {
        // A positive pre-gain must push more of the band into the saturator (more harmonics).
        const auto source = [](int, int i) { return 0.1f * tone(1000.0, i); };
        const auto setup = [](auto& p, float pregain) {
            band(p, 2, zldsp::filter::kPeak, 1000.f, 0.f);
            set(p, "sat_on2", 1.f);
            set(p, "sat_drive2", 60.f);
            set(p, "sat_type2", 0.f);
            set(p, "sat_pregain2", pregain);
        };
        const auto unity = render([&](auto& p) { setup(p, 0.f); }, source);
        const auto pushed = render([&](auto& p) { setup(p, 24.f); }, source);
        // Compare distortion ratio (harmonics relative to the fundamental); the auto-gain comp keeps the
        // level roughly constant, so the ratio — not the absolute harmonic — shows the added saturation.
        const auto thd_unity = amplitude(unity[0], 2000.0) / std::max(amplitude(unity[0], 1000.0), 1e-6);
        const auto thd_pushed = amplitude(pushed[0], 2000.0) / std::max(amplitude(pushed[0], 1000.0), 1e-6);
        require(thd_pushed > 1.3 * thd_unity, "pre-gain did not increase saturation");
    }

    void testPreGainCompensatesLevel() {
        // Pushing with pre-gain must not make the band louder: the loudness the shaper adds is
        // compensated from the actual clipping amount, not just by the pre-gain value.
        const auto source = [](int, int i) { return 0.1f * tone(1000.0, i); };
        const auto setup = [](auto& p, float pregain) {
            band(p, 2, zldsp::filter::kPeak, 1000.f, 0.f);
            set(p, "sat_on2", 1.f);
            set(p, "sat_drive2", 75.f);
            set(p, "sat_type2", 0.f);
            set(p, "sat_pregain2", pregain);
        };
        const auto clean = render([&](auto& p) {
            band(p, 2, zldsp::filter::kPeak, 1000.f, 0.f); // Color off: the reference level
        }, source);
        const auto pushed = render([&](auto& p) { setup(p, 24.f); }, source);
        const auto rms_clean = signalRms(clean[0]);
        const auto rms_pushed = signalRms(pushed[0]);
        require(rms_clean > 0.001, "pre-gain baseline produced no signal");
        // Without compensation +24 dB of pre-gain would be many times louder; it must not exceed the
        // clean band level.
        require(rms_pushed < 1.5 * rms_clean, "pre-gain made the band louder despite compensation");
    }

    void testSoloHearsColor() {
        // Soloing a colored band must play that band's saturation (the solo path replaces the output).
        const auto source = [](int, int i) { return 0.1f * tone(1000.0, i); };
        const auto setup = [&](auto& p, bool color) {
            band(p, 2, zldsp::filter::kPeak, 1000.f, 0.f);
            set(p, "sat_on2", color ? 1.f : 0.f);
            set(p, "sat_drive2", 90.f);
            set(p, "sat_type2", 0.f);
            p.getController().setEditorON(true);
            p.getController().setSoloWholeIdx(2);
        };
        const auto with_color = render([&](auto& p) { setup(p, true); }, source);
        const auto without = render([&](auto& p) { setup(p, false); }, source);
        const auto h_color = amplitude(with_color[0], 2000.0);
        const auto h_clean = amplitude(without[0], 2000.0);
        require(h_color > 0.001, "soloed colored band produced no harmonic");
        require(h_color > 4.f * h_clean, "solo did not apply the band's Color");
    }

    void testCharactersAndRecall() {
        const auto setup = [](auto& p, float type, float mix) {
            band(p, 0, zldsp::filter::kPeak, 1000.f, 0.f);
            set(p, "sat_on0", 1.f);
            set(p, "sat_drive0", 75.f);
            set(p, "sat_type0", type);
            set(p, "sat_mix0", mix);
            set(p, "shape0", 42.f);
        };
        const auto source = [](int, int i) { return 0.35f * tone(1000.0, i); };
        const auto solid = render([&](auto& p) { setup(p, 0.f, 100.f); }, source);
        const auto tube = render([&](auto& p) {
            PluginProcessor saved;
            setup(saved, 1.f, 100.f);
            juce::MemoryBlock state;
            saved.getStateInformation(state);
            p.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
            require(p.parameters_.getRawParameterValue("shape0")->load() > 41.9f, "Shape did not round-trip");
        }, source);
        const auto clean = render([&](auto& p) { setup(p, 1.f, 0.f); }, source);
        require(amplitude(tube[0], 2000.0) > 0.001, "Tube->Transformer is missing measurable second harmonic");
        require(amplitude(solid[0], 2000.0) > 0.001, "Tape is missing measurable second harmonic");
        require(std::abs(amplitude(clean[0], 1000.0) - 0.35) < 0.001, "zero Mix is not clean");
    }

    void testDynamicsCompress() {
        // Enabling dynamics on a loud boosted band must reduce its gain (compression).
        const auto source = [](int, int i) { return 0.5f * tone(1000.0, i); };
        const auto setup = [](auto& p, bool dyn) {
            band(p, 2, zldsp::filter::kPeak, 1000.f, 12.f);
            set(p, "target_gain2", -12.f);
            set(p, "dynamic_on2", dyn ? 1.f : 0.f);
            set(p, "dynamic_bypass2", 0.f);
            set(p, "dynamic_mode2", 0.f); // absolute
            set(p, "threshold_abs2", -40.f);
            set(p, "knee_width2", 12.f);
            set(p, "attack2", 16.f);
            set(p, "release2", 80.f);
        };
        const auto off = render([&](auto& p) { setup(p, false); }, source);
        const auto on = render([&](auto& p) { setup(p, true); }, source);
        const auto a_off = amplitude(off[0], 1000.0);
        const auto a_on = amplitude(on[0], 1000.0);
        require(a_off > 0.05, "dynamics baseline lost the band");
        require(a_on < 0.85f * a_off, "enabling dynamics did not compress the band");
    }

    void testCutoffShape() {
        const auto signal = [](int, int i) { return 0.1f * tone(1000.0, i) + 0.1f * tone(100.0, i); };
        const auto setup = [](auto& p, float shape) {
            band(p, 0, zldsp::filter::kHighPass, 1000.f, 0.f);
            set(p, "shape0", shape);
        };
        const auto flat = render([&](auto& p) { setup(p, 0.f); }, signal);
        const auto shaped = render([&](auto& p) { setup(p, 100.f); }, signal);
        require(amplitude(shaped[0], 1000.0) > 1.8 * amplitude(flat[0], 1000.0), "HP Shape must lift its cutoff");
        require(amplitude(shaped[0], 100.0) < 0.003, "HP Shape must retain low frequency rejection");
    }

    void testDynamicShapeTargets() {
        using Filter = zldsp::filter::Ideal<float, zlp::Controller::kFilterSize>;
        Filter ideal, secondary;
        ideal.prepare(rate);
        secondary.prepare(rate);
        zldsp::filter::SpecResponse<float> response;
        response.prepare(512);
        zldsp::vector::aligned_vector<float> ws(257), scratch(256);
        zldsp::filter::IdealBase<float>::calculateWs(ws);
        ws.resize(256);
        zldsp::filter::FilterParameters parameters{zldsp::filter::kPeak, 2, 1000.0, 9.0, 0.707};
        constexpr auto shape = 0.55f;
        response.updateBaseResponse(parameters, ideal, ws, shape, secondary, scratch);
        response.updateDiffResponse(parameters, ideal, ws, shape, secondary, scratch);
        const auto& diff = response.getDiffResponse();
        require(std::all_of(diff.begin(), diff.end(), [](float x) { return std::abs(x) < 1e-6f; }),
                "identical shaped base and target produced a dynamic change");
        parameters.gain = -6.0;
        response.updateDiffResponse(parameters, ideal, ws, shape, secondary, scratch);
        std::array target_ws{ws[64]};
        std::array target_power{ideal.getCenterMagnitudeSquare(target_ws[0])};
        std::array<float, 1> single_scratch{};
        zldsp::filter::applyShape(parameters, shape, ideal, secondary, std::span<float>{target_ws},
                                 std::span<float>{target_power}, std::span<float>{single_scratch});
        require(std::abs(std::exp(response.getBaseResponse()[64] + 2.f * diff[64]) - target_power[0]) < 2e-5f,
                "dynamic target differs from the displayed Shape response");
    }

    void testPhaseAndLive() {
        const auto input = [](int, int i) { return 0.2f * tone(1000.0, i); };
        for (bool live : {false, true}) {
            int latency = -1;
            const auto dry = render([live](auto& p) { set(p, "eq_engine", static_cast<float>(live)); },
                                    input, 64, 257, juce::AudioChannelSet::stereo(), 0, false, &latency);
            const auto rotated = render([live](auto& p) {
                set(p, "eq_engine", static_cast<float>(live));
                band(p, 0, zldsp::filter::kPeak, 1000.f, 12.f);
                set(p, "vari_phase0", 1.f);
                set(p, "lr_mode0", 1.f);
            }, input);
            require(latency == (live ? 0 : 4096), "wrong processing-engine latency");
            const auto transfer = component(rotated[0], 1000.0) / component(dry[0], 1000.0);
            require(std::abs(std::abs(transfer) - 1.0) < 0.005, "Vari-Phase must not change amplitude");
            require(std::abs(std::arg(transfer)) > 2.8, "Vari-Phase did not rotate around the center frequency");
            require(std::abs(component(rotated[1], 1000.0) - component(dry[1], 1000.0)) < 2e-5,
                    "left-channel phase rotation changed the right channel");
        }
    }

    void testLevelMatchedComparison() {
        const auto source = [](int, int i) { return 0.1f * tone(1000.0, i); };
        const auto result = render([](auto& p) {
            band(p, 0, zldsp::filter::kFlatGain, 1000.f, 9.f);
            p.getController().setABMatch(true);
        }, source);
        require(std::abs(std::abs(component(result[0], 1000.0, 72000)) - 0.1) < 0.005,
                "loudness matching did not compensate steady broadband gain");
    }

    void measureColorAliasing() {
        constexpr double frequency = 17000.0;
        for (bool live : {false, true}) {
            const auto output = render([live](auto& p) {
                set(p, "eq_engine", static_cast<float>(live));
                band(p, 0, zldsp::filter::kPeak, static_cast<float>(frequency), 0.f);
                set(p, "sat_on0", 1.f);
                set(p, "sat_type0", 1.f); // bright transformer: no tape HF roll-off in the alias probe
                set(p, "sat_drive0", 85.f);
            }, [](int, int i) { return 0.125f * tone(frequency, i); });
            const auto fundamental = amplitude(output[0], frequency);
            // The third harmonic (51 kHz) folds to 3 kHz at 48 kHz.
            const auto alias = amplitude(output[0], 3000.0);
            require(fundamental > 0.01, "color alias probe lost the fundamental");
            if (!live) {
                // The spectral engine oversamples the shaper 2x, which should strongly suppress the fold.
                require(alias / fundamental < 0.001, "spectral 2x oversampling did not suppress the alias");
            } else {
                // The Live engine now also oversamples 2x (FIR); this should noticeably reduce the fold.
                require(alias / fundamental < 0.03, "live 2x oversampling did not reduce the alias");
            }
            std::cout << (live ? "Live" : "Spectral") << " 17 kHz probe: third-harmonic alias "
                      << 20.0 * std::log10(std::max(alias / fundamental, 1e-12)) << " dBc\n";
        }
    }

    void testLegacyDefaultsAndHarmonicSlot() {
        PluginProcessor saved;
        juce::MemoryBlock bytes;
        set(saved, "gain0", 3.f);
        saved.getStateInformation(bytes);
        auto xml = juce::AudioProcessor::getXmlFromBinary(bytes.getData(), static_cast<int>(bytes.getSize()));
        require(xml != nullptr, "could not read saved state");
        auto tree = juce::ValueTree::fromXml(*xml);
        auto values = tree.getChildWithName("Para");
        for (int i = values.getNumChildren(); --i >= 0;) {
            const auto id = values.getChild(i)["id"].toString();
            if (id.startsWith("sat_") || id.startsWith("shape") || id.startsWith("vari_phase") || id == "eq_engine") {
                values.removeChild(i, nullptr);
            }
        }
        xml = tree.createXml();
        juce::AudioProcessor::copyXmlToBinary(*xml, bytes);
        PluginProcessor p;
        set(p, "eq_engine", 1.f);
        set(p, "sat_type0", 1.f);
        set(p, "shape0", 50.f);
        p.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
        for (const auto* id : {"eq_engine", "sat_type0", "shape0"}) {
            require(std::abs(p.parameters_.getRawParameterValue(id)->load()) < 1e-6f, "missing legacy parameter did not reset");
        }
        require(p.parameters_.getRawParameterValue("gain0")->load() > 2.99f, "existing EQ parameter did not restore");
        require(!p.parameters_.getParameter("sat_harmonic0")->isAutomatable(), "legacy character control is automatable");
    }

    juce::Button* findButton(juce::Component& parent, const juce::String& label) {
        if (auto* button = dynamic_cast<juce::Button*>(&parent); button != nullptr && button->getButtonText() == label) {
            return button;
        }
        for (auto* child : parent.getChildren()) {
            if (auto* button = findButton(*child, label)) { return button; }
        }
        return nullptr;
    }

    bool visibleWithin(const juce::Component& child, const juce::Component& root) {
        for (auto* node = &child; node != nullptr; node = node->getParentComponent()) {
            if (!node->isVisible()) { return false; }
            if (node == &root) { return true; }
        }
        return false;
    }

    juce::Component* findControl(juce::Component& parent, juce::StringRef id) {
        if (auto* child = parent.findChildWithID(id)) { return child; }
        for (auto* child : parent.getChildren()) {
            if (auto* match = findControl(*child, id)) { return match; }
        }
        return nullptr;
    }

    void testEditorControls() {
        PluginProcessor p;
        zlstate::DummyProcessor ui_processor;
        juce::AudioProcessorValueTreeState ui_parameters(ui_processor, nullptr, "UI", zlstate::getStateParameterLayout());
        zlgui::UIState ui(ui_parameters);
        ui.gui.setFontSize(600.f * 0.016f * 0.9f);
        zlpanel::multilingual::TooltipHelper tooltip(zlpanel::multilingual::kLang_en);
        zlpanel::ControlPanel panel(p, ui, tooltip);
        panel.setVisible(true);
        panel.setSize(panel.getIdealWidth(), panel.getIdealHeight());
        require(panel.getWidth() <= 600, "band controls exceed the default editor width");
        auto click = [&](const char* label) {
            auto* button = findButton(panel, label);
            require(button != nullptr && visibleWithin(*button, panel), label);
            require(button->getWidth() > 0 && button->getHeight() > 0, "button is clipped");
            button->onClick();
        };
        click("HP +");
        panel.updateBand();
        require(p.parameters_.getRawParameterValue("filter_status0")->load() > 1.5f, "band strip did not create a band");
        require(zlp::PFilterType::convertToFilterType(
                    p.parameters_.getRawParameterValue("filter_type0")->load()) == zldsp::filter::kHighPass,
                "Band 1 was not created as a fixed high pass");
        require(std::abs(p.parameters_.getRawParameterValue("sat_drive0")->load() - 30.f) < .01f,
                "new band does not have the starter Drive value");
        require(p.parameters_.getRawParameterValue("sat_on0")->load() < .5f, "new band has Color on by default");
        require(p.parameters_.getParameter("sat_drive0")->getDefaultValue() < .01f,
                "legacy Drive parameter default changed");
        click("Color");
        auto* character = findButton(panel, "Tape");
        auto* tube = findButton(panel, "Tube->Xfmr");
        auto* power = findButton(panel, "Color: Off");
        auto* status = dynamic_cast<juce::Label*>(findControl(panel, "color_status"));
        require(character != nullptr && tube != nullptr && visibleWithin(*character, panel), "Color controls not visible");
        require(power != nullptr && visibleWithin(*power, panel) && power->getComponentID() == "sat_on0",
                "Color power is not attached to the selected band");
        require(status != nullptr && status->getText() == "Turn Color on to hear saturation", "missing Color disabled hint");
        for (const auto* id : {"sat_pregain0", "sat_drive0", "sat_mix0"}) {
            const auto* amount = findControl(panel, id);
            require(amount != nullptr && visibleWithin(*amount, panel)
                    && amount->getHeight() >= zlpanel::getSliderHeight(ui.gui.getFontSize()),
                    "Color amount controls are clipped at default size");
        }
        require(!tube->isEnabled() && !character->isEnabled(), "Color controls should be dimmed while off");
        power->setToggleState(true, juce::sendNotificationSync);
        panel.repaintCallBackSlow();
        require(power->getButtonText() == "Color: On" && tube->isEnabled(), "Color switch did not enable controls");
        require(p.parameters_.getRawParameterValue("sat_on0")->load() > .5f, "Color switch did not update the parameter");
        const auto* band = findButton(panel, juce::String("HP ") + juce::String::fromUTF8("\xC2\xB7") + " Color");
        require(band != nullptr, "band strip lost Color indicator");
        require(character->getComponentID() == "sat_type0", "Color toggle is not attached to the selected band");
        tube->onClick();
        panel.repaintCallBackSlow();
        require(tube->getToggleState() && !character->getToggleState()
                && p.parameters_.getRawParameterValue("sat_type0")->load() > .5f, "Tube selector did not update the parameter");
        set(p, "sat_type0", 0.f);
        panel.repaintCallBackSlow();
        require(character->getToggleState() && !tube->getToggleState(), "Color selector did not follow host automation");
        for (const auto& [id, value, text] : std::array{
                 std::tuple{"sat_drive0", 0.f, "No color — Drive 0%"},
                 std::tuple{"sat_mix0", 0.f, "No color — Mix 0%"},
                 std::tuple{"filter_status0", 1.f, "Band bypassed"},
                 std::tuple{"total_bypass", 1.f, "Plug-in bypassed"}}) {
            auto* parameter = p.parameters_.getParameter(id);
            const auto previous = parameter->getValue();
            set(p, id, value);
            panel.repaintCallBackSlow();
            require(status->getText() == juce::String::fromUTF8(text), "Color did not explain why it is inaudible");
            parameter->setValueNotifyingHost(previous);
        }
        set(p, "filter_status1", 2.f);
        set(p, "dynamic_on1", 1.f);
        set(p, "dynamic_delta1", 1.f);
        panel.repaintCallBackSlow();
        require(status->getText() == juce::String::fromUTF8("Delta monitoring — Color not heard"),
                "another band's Delta state was not detected");
        set(p, "eq_engine", 1.f);
        panel.repaintCallBackSlow();
        require(status->getText().isEmpty(), "Delta should not block Color in Live mode");
        set(p, "eq_engine", 0.f);
        set(p, "dynamic_delta1", 0.f);
        ui.setIsEditorShowing(true);
        ui.setSoloWholeIdx(1);
        panel.repaintCallBackSlow();
        require(status->getText() == juce::String::fromUTF8("Solo monitoring — Color not heard"), "Solo did not show a Color warning");
        ui.setSoloWholeIdx(0);
        panel.repaintCallBackSlow();
        require(status->getText() != juce::String::fromUTF8("Solo monitoring \xE2\x80\x94 Color not heard"),
                "soloing the selected band should let its Color be heard");
        ui.setSoloWholeIdx(2 * zlp::kBandNum);
        ui.setIsEditorShowing(false);
        set(p, "dynamic_on0", 1.f);
        panel.repaintCallBackSlow();
        require(visibleWithin(*character, panel), "dynamics hid the Color tab controls");
        click("Dynamics");
        require(!visibleWithin(*character, panel), "Color controls overlap the Dynamics view");
        auto* dyn_power = dynamic_cast<juce::Button*>(
            findControl(panel, zlp::PDynamicON::kID + std::to_string(ui.getSelectedBand())));
        require(dyn_power != nullptr && visibleWithin(*dyn_power, panel),
                "Dynamics view does not expose the compression power button");
        click("EQ");
        auto* phase = findButton(panel, "Vari-Phase");
        require(phase != nullptr && visibleWithin(*phase, panel), "Vari-Phase is not visible from EQ");
        require(findButton(panel, "Odd/Even") == nullptr, "Odd/Even is still present");
        require(findButton(panel, "SAT") == nullptr, "duplicate SAT button is still present");

        zlpanel::TopPanel top(p, ui, tooltip);
        top.setVisible(true);
        top.setSize(600, top.getIdealHeight());
        for (const auto* label : {"A", "Match", "Spectral", "Size"}) {
            auto* button = findButton(top, label);
            require(button != nullptr && visibleWithin(*button, top) && button->getWidth() > 0,
                    "top-bar control unavailable at default width");
        }
        constexpr std::array widths{600, 750, 900, 1200};
        for (size_t i = 0; i < zlstate::kWindowScalePresets.size(); ++i) {
            const auto size = zlstate::getWindowPresetSize(zlstate::kWindowScalePresets[i]);
            require(size.x == widths[i] && size.y == juce::roundToInt(371.0 * size.x / 600.0),
                    "window preset does not scale the entire editor proportionally");
        }
        zlpanel::MainPanel main(p, ui, zlpanel::multilingual::kLang_en);
        for (const auto size : {juce::Point<int>{600, 371}, {750, 464}, {900, 557}, {1200, 742}, {1400, 345}}) {
            main.setSize(size.x, size.y);
            require(main.getLocalBounds().contains(main.getControlPanel().getBounds()),
                    "band controls extend beyond the resized editor");
        }
        auto* swap = findButton(top, "A");
        set(p, "gain0", 3.f);
        swap->onClick();
        set(p, "gain0", -5.f);
        set(p, "eq_engine", 1.f);
        swap->onClick();
        require(p.parameters_.getRawParameterValue("gain0")->load() > 2.99f, "A/B did not restore slot A");
        require(p.parameters_.getRawParameterValue("eq_engine")->load() > 0.5f, "A/B changed the latency mode");
        swap->onClick();
        require(p.parameters_.getRawParameterValue("gain0")->load() < -4.99f, "A/B did not restore slot B");
    }

    void testDynamicsPower() {
        PluginProcessor p;
        zlstate::DummyProcessor ui_processor;
        juce::AudioProcessorValueTreeState ui_parameters(ui_processor, nullptr, "UI", zlstate::getStateParameterLayout());
        zlgui::UIState ui(ui_parameters);
        ui.gui.setFontSize(600.f * 0.016f * 0.9f);
        zlpanel::multilingual::TooltipHelper tooltip(zlpanel::multilingual::kLang_en);
        zlpanel::ControlPanel panel(p, ui, tooltip);
        panel.setVisible(true);
        panel.setSize(panel.getIdealWidth(), panel.getIdealHeight());

        // Create a normal (peak) band in a middle slot, then open the Dynamics view.
        auto* slot = findButton(panel, "Band 3 +");
        require(slot != nullptr && visibleWithin(*slot, panel), "middle band slot missing");
        slot->onClick();
        panel.updateBand();
        auto* dyn_tab = findButton(panel, "Dynamics");
        require(dyn_tab != nullptr, "Dynamics tab missing");
        dyn_tab->onClick();
        panel.repaintCallBackSlow();

        auto* power = dynamic_cast<juce::Button*>(findControl(panel, "dynamic_on2"));
        require(power != nullptr && visibleWithin(*power, panel), "dynamics power is not shown for a peak band");
        require(power->isEnabled(), "dynamics power is disabled for a peak band");
        // Activate it like a real click and confirm the compressor parameter flips on.
        power->setToggleState(false, juce::dontSendNotification);
        power->setToggleState(true, juce::sendNotificationSync);
        if (power->onClick) {
            power->onClick();
        }
        panel.repaintCallBackSlow();
        require(p.parameters_.getRawParameterValue("dynamic_on2")->load() > 0.5f,
                "dynamics power did not enable the compressor");
        require(p.parameters_.getRawParameterValue("dynamic_bypass2")->load() < 0.5f,
                "compressor still bypassed after power on");
    }
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI juce;
    try {
        if (argc == 2 && juce::String(argv[1]) == "--editor") {
            testEditorControls();
            testDynamicsPower();
            std::cout << "EQ-Sat editor smoke checks passed\n";
            return 0;
        }
        testBypassAndOversizedMono();
        testRepeatedPrepare();
        testLowPassSideColor(false);
        testLowPassSideColor(true);
        testHighPassSideColor(false);
        testHighPassSideColor(true);
        testColorNoCrossBandBleed();
        testColorBoostIndependent();
        testSatPreGain();
        testPreGainCompensatesLevel();
        testSoloHearsColor();
        testCharactersAndRecall();
        testDynamicsCompress();
        testCutoffShape();
        testDynamicShapeTargets();
        testPhaseAndLive();
        testLevelMatchedComparison();
        measureColorAliasing();
        testLegacyDefaultsAndHarmonicSlot();
        std::cout << "EQ-Sat render checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}