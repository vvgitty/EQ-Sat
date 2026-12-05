// Copyright (C) 2026 - zsliu98
// This file is part of ZLSpectrumEqualizer
//
// ZLSpectrumEqualizer is free software: you can redistribute it and/or modify it under the terms of the GNU Affero General Public License Version 3 as published by the Free Software Foundation.
//
// ZLSpectrumEqualizer is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License along with ZLSpectrumEqualizer. If not, see <https://www.gnu.org/licenses/>.

#include "control_panel.hpp"

namespace zlpanel {
    ControlPanel::ControlPanel(PluginProcessor& p, zlgui::UIState& base,

                               const multilingual::TooltipHelper& tooltip_helper) :
        p_ref_(p), base_(base),
        left_control_panel_(p, base, tooltip_helper),
        right_control_panel_(p, base, tooltip_helper) {
        addAndMakeVisible(mouse_event_eater_);

        left_control_panel_.setBufferedToImage(true);
        addAndMakeVisible(left_control_panel_);

        right_control_panel_.setBufferedToImage(true);
        addChildComponent(right_control_panel_);
        for (size_t band = 0; band < std::min(size_t{6}, zlp::kBandNum); ++band) {
            auto button = std::make_unique<zlgui::button::ClickTextButton>(base.gui, juce::String(band + 1),
                "Select band; click an empty slot to create a filter");
            button->getLAF().setJustification(juce::Justification::centred);
            button->getButton().onClick = [this, band] { selectSlot(band); };
            addAndMakeVisible(*button);
            band_buttons_.push_back(std::move(button));
        }
        updateBandStrip();

        setInterceptsMouseClicks(false, true);
    }

    ControlPanel::~ControlPanel() {
    }

    int ControlPanel::getIdealWidth() const {
        return left_control_panel_.getIdealWidth() + right_control_panel_.getIdealWidth();
    }

    int ControlPanel::getIdealHeight() const {
        return getBandControlHeight(base_.gui.getFontSize());
    }

    void ControlPanel::resized() {
        const auto font_size = base_.gui.getFontSize();
        auto bound = getLocalBounds();
        const auto padding = getPaddingSize(font_size);

        mouse_event_eater_.setBounds(bound.reduced(padding));
        auto strip = bound.removeFromTop(getButtonSize(font_size));
        for (size_t i = 0; i < band_buttons_.size(); ++i) {
            band_buttons_[i]->setBounds(strip.removeFromLeft(strip.getWidth() / static_cast<int>(band_buttons_.size() - i)));
        }
        left_control_panel_.setBounds(bound.removeFromLeft(left_control_panel_.getIdealWidth()));
        right_control_panel_.setBounds(bound);
    }

    void ControlPanel::repaintCallBack() {
    }

    void ControlPanel::repaintCallBackSlow() {
        updateBandStrip();
        if (dynamic_on_ptr_ != nullptr) {
            const auto live = getValue(p_ref_.parameters_, zlp::PEngineMode::kID) > .5f;
            const auto dynamic_on = !live && phase_on_ptr_->load(std::memory_order::relaxed) < .5f
                && dynamic_on_ptr_->load(std::memory_order::relaxed) > .5f;
            if (dynamic_on != c_dynamic_on_) {
                c_dynamic_on_ = dynamic_on;
                left_control_panel_.turnOnOffDynamic(c_dynamic_on_);
            }
            left_control_panel_.repaintCallBackSlow();
            right_control_panel_.repaintCallBackSlow();
        }
    }

    void ControlPanel::updateBand() {
        if (base_.getSelectedBand() < zlp::kBandNum) {
            const auto band = base_.getSelectedBand();
            if (zlp::isFixedTypeBand(band)) {
                auto* filter_type = p_ref_.parameters_.getParameter(zlp::PFilterType::kID + std::to_string(band));
                const auto want = filter_type->convertTo0to1(
                    static_cast<float>(zlp::PFilterType::convertToIdx(zlp::getFixedBandType(band))));
                if (std::abs(filter_type->getValue() - want) > 1.0e-3f) {
                    updateValue(filter_type, want);
                }
            }
            const auto band_s = std::to_string(band);
            dynamic_on_ptr_ = p_ref_.parameters_.getRawParameterValue(zlp::PDynamicON::kID + band_s);
            phase_on_ptr_ = p_ref_.parameters_.getRawParameterValue(zlp::PVariPhase::kID + band_s);
            c_dynamic_on_ = dynamic_on_ptr_->load(std::memory_order::relaxed) > .5f;
            left_control_panel_.turnOnOffDynamic(c_dynamic_on_);
            left_control_panel_.updateBand();
            right_control_panel_.updateBand();
            left_control_panel_.setVisible(true);
            right_control_panel_.setVisible(true);
        } else {
            dynamic_on_ptr_ = nullptr;
            phase_on_ptr_ = nullptr;
            right_control_panel_.updateBand();
            left_control_panel_.setVisible(false);
            right_control_panel_.setVisible(false);
        }
        repaintCallBackSlow();
    }

    void ControlPanel::updateSampleRate(const double sample_rate) {
        const auto freq_max = freq_helper::getSliderMax(sample_rate);
        left_control_panel_.updateFreqMax(freq_max);
    }

    void ControlPanel::selectSlot(const size_t band) {
        const auto suffix = std::to_string(band);
        auto* status = p_ref_.parameters_.getParameter(zlp::PFilterStatus::kID + suffix);
        if (status->getValue() < 0.25f) {
            band_helper::initialiseNewBand(p_ref_, band);
            constexpr std::array frequencies{35.f, 120.f, 450.f, 1800.f, 6500.f, 16000.f};
            const auto type = zlp::getFixedBandType(band);
            for (const auto* id : {zlp::PGain::kID, zlp::PQ::kID, zlp::POrder::kID, zlp::PLRMode::kID}) {
                auto* parameter = p_ref_.parameters_.getParameter(id + suffix);
                updateValue(parameter, parameter->getDefaultValue());
            }
            auto* freq = p_ref_.parameters_.getParameter(zlp::PFreq::kID + suffix);
            auto* filter_type = p_ref_.parameters_.getParameter(zlp::PFilterType::kID + suffix);
            updateValue(freq, freq->convertTo0to1(frequencies[band]));
            updateValue(filter_type, filter_type->convertTo0to1(static_cast<float>(zlp::PFilterType::convertToIdx(type))));
            updateValue(status, 1.f);
        }
        base_.setSelectedBand(band);
    }

    void ControlPanel::updateBandStrip() {
        for (size_t band = 0; band < band_buttons_.size(); ++band) {
            const auto suffix = std::to_string(band);
            const auto status = getValue(p_ref_.parameters_, zlp::PFilterStatus::kID + suffix);
            juce::String text = zlp::isHighPassBand(band) ? juce::String("HP")
                : zlp::isLowPassBand(band) ? juce::String("LP")
                : "Band " + juce::String(band + 1);
            auto& button = band_buttons_[band]->getButton();
            const auto color_on = status > 1.5f && getValue(p_ref_.parameters_, zlp::PSatON::kID + suffix) > .5f;
            if (status < .5f) {
                text += " +";
            } else if (status < 1.5f) {
                text += juce::String::fromUTF8(" \xE2\x80\xA2");
            } else if (color_on) {
                text += juce::String::fromUTF8(" \xC2\xB7 Color");
            }
            button.setButtonText(text);
            button.setToggleState(base_.getSelectedBand() == band, juce::dontSendNotification);
        }
    }
}
