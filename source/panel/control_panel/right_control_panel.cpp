// Copyright (C) 2026 - zsliu98
// This file is part of ZLSpectrumEqualizer
//
// ZLSpectrumEqualizer is free software: you can redistribute it and/or modify it under the terms of the GNU Affero General Public License Version 3 as published by the Free Software Foundation.
//
// ZLSpectrumEqualizer is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License along with ZLSpectrumEqualizer. If not, see <https://www.gnu.org/licenses/>.

#include "right_control_panel.hpp"
#include "BinaryData.h"

namespace zlpanel {
    RightControlPanel::RightControlPanel(PluginProcessor& p,
                                         zlgui::UIState& base,
                                         const multilingual::TooltipHelper& tooltip_helper) :
        p_ref_(p), base_(base), updater_(),
        control_background_(base),
        bypass_button_(base.gui,
                       juce::Drawable::createFromImageData(BinaryData::bypass_svg, BinaryData::bypass_svgSize),
                       true, tooltip_helper.getToolTipText(multilingual::kBandDynamicBypass)),
        delta_button_(base.gui,
                      juce::Drawable::createFromImageData(BinaryData::delta_svg, BinaryData::delta_svgSize),
                      true, tooltip_helper.getToolTipText(multilingual::kBandDynamicDelta)),
        mode_box_(zlp::PDynamicMode::kChoices, base.gui,
                  tooltip_helper.getToolTipText(multilingual::kBandDynamicMode),
                  {tooltip_helper.getToolTipText(multilingual::kBandDynamicAbs),
                   tooltip_helper.getToolTipText(multilingual::kBandDynamicBand),
                   tooltip_helper.getToolTipText(multilingual::kBandDynamicRelative)}),
        th_slider_abs_("Threshold", base.gui,
                       tooltip_helper.getToolTipText(multilingual::kBandDynamicAbsThreshold)),
        th_slider_band_("Threshold", base.gui,
                        tooltip_helper.getToolTipText(multilingual::kBandDynamicBandThreshold)),
        th_slider_rel_("Threshold", base.gui,
                       tooltip_helper.getToolTipText(multilingual::kBandDynamicRelativeThreshold)),
        knee_slider_("Knee", base.gui,
                     tooltip_helper.getToolTipText(multilingual::kBandDynamicKnee)),
        attack_slider_("Attack", base.gui,
                       tooltip_helper.getToolTipText(multilingual::kBandDynamicAttack)),
        release_slider_("Release", base.gui,
                        tooltip_helper.getToolTipText(multilingual::kBandDynamicRelease)),
        sat_drive_slider_("Drive", base.gui,
                          tooltip_helper.getToolTipText(multilingual::kBandSatDrive)),
        sat_pregain_slider_("Pre", base.gui,
                            "Extra gain into the saturator; higher pushes more of the band into the nonlinearity"),
        sat_mix_slider_("Mix", base.gui, tooltip_helper.getToolTipText(multilingual::kBandSatMix)),
        dynamics_power_(base.gui, "Dynamics: Off", tooltip_helper.getToolTipText(multilingual::kBandDynamic)),
        color_power_(base.gui, "Color: Off", tooltip_helper.getToolTipText(multilingual::kBandSatOn)),
        solid_state_button_(base.gui, "Solid-State", tooltip_helper.getToolTipText(multilingual::kBandSatType)),
        tube_button_(base.gui, "Tube", tooltip_helper.getToolTipText(multilingual::kBandSatType)),
        color_label_laf_(base.gui),
        color_band_label_("", ""), color_status_("", ""),
        shape_slider_("Shape", base.gui,
                      tooltip_helper.getToolTipText(multilingual::kBandShape)),
        phase_button_(base.gui, "Vari-Phase", "Use this band's frequency and Q to rotate phase without changing EQ magnitude"),
        eq_tab_(base.gui, "EQ", "Show EQ shape controls"),
        color_tab_(base.gui, "Color", "Show saturation controls"),
        dynamics_tab_(base.gui, "Dynamics", "Show dynamics controls (processed only by the Spectral engine)"),
        engine_ref_(p.parameters_.getRawParameterValue(zlp::PEngineMode::kID)) {
        control_background_.setBufferedToImage(true);
        addAndMakeVisible(control_background_);

        bypass_button_.setImageAlpha(1.f, 1.f, .5f, .75f);
        bypass_button_.setBufferedToImage(true);
        addAndMakeVisible(bypass_button_);

        delta_button_.setImageAlpha(.5f, .75f, 1.f, 1.f);
        delta_button_.setBufferedToImage(true);
        addAndMakeVisible(delta_button_);

        mode_box_.setBufferedToImage(true);
        addAndMakeVisible(mode_box_);

        th_slider_abs_.setBufferedToImage(true);
        addChildComponent(th_slider_abs_);
        th_slider_band_.setBufferedToImage(true);
        addChildComponent(th_slider_band_);
        th_slider_rel_.setBufferedToImage(true);
        addChildComponent(th_slider_rel_);

        knee_slider_.setBufferedToImage(true);
        addAndMakeVisible(knee_slider_);

        attack_slider_.setBufferedToImage(true);
        addAndMakeVisible(attack_slider_);

        release_slider_.setBufferedToImage(true);
        addAndMakeVisible(release_slider_);

        sat_drive_slider_.setBufferedToImage(true);
        addChildComponent(sat_drive_slider_);

        sat_pregain_slider_.setBufferedToImage(true);
        addChildComponent(sat_pregain_slider_);

        sat_mix_slider_.setBufferedToImage(true);
        addChildComponent(sat_mix_slider_);

        color_power_.getButton().setClickingTogglesState(true);
        color_power_.getButton().onClick = [this] { updateColorControls(); };
        solid_state_button_.getButton().onClick = [this] {
            if (color_type_parameter_ != nullptr) { updateValue(color_type_parameter_, 0.f); }
            updateColorControls();
        };
        tube_button_.getButton().onClick = [this] {
            if (color_type_parameter_ != nullptr) { updateValue(color_type_parameter_, 1.f); }
            updateColorControls();
        };

        // The Dynamics view owns the only control that turns compression on for the selected band.
        dynamics_power_.getButton().setClickingTogglesState(true);
        dynamics_power_.getButton().onClick = [this] {
            if (const auto band = base_.getSelectedBand(); band < zlp::kBandNum) {
                const auto max_idx = std::round(p_ref_.parameters_NA_.getRawParameterValue(
                    zlstate::PEQMaxDB::kID)->load(std::memory_order::relaxed));
                band_helper::turnOnOffDynamic(p_ref_, band, dynamics_power_.getButton().getToggleState(),
                                              base_.getCurveDBScale(static_cast<size_t>(max_idx)));
            }
            updateDynamicsPower();
        };
        for (auto* button : {&color_power_, &dynamics_power_, &solid_state_button_, &tube_button_}) {
            button->getLAF().setJustification(juce::Justification::centred);
            button->setBackgroundPainter([this](juce::Graphics& g, juce::Button& b, bool hover, bool) {
                auto rect = b.getLocalBounds().toFloat().reduced(1.f);
                g.setColour(base_.gui.getTextColour().withAlpha(b.getToggleState() ? .23f : hover ? .16f : .09f));
                g.fillRoundedRectangle(rect, 3.f);
            });
            addChildComponent(*button);
        }
        color_label_laf_.setFontScale(1.f);
        for (auto* label : {&color_band_label_, &color_status_}) {
            label->setLookAndFeel(&color_label_laf_);
            label->setJustificationType(juce::Justification::centred);
            label->setInterceptsMouseClicks(false, false);
            addChildComponent(*label);
        }
        color_status_.setComponentID("color_status");

        shape_slider_.setBufferedToImage(true);
        addChildComponent(shape_slider_);
        phase_button_.getLAF().setJustification(juce::Justification::centred);
        phase_button_.getButton().setClickingTogglesState(true);
        addChildComponent(phase_button_);
        const std::array tabs{&eq_tab_, &color_tab_, &dynamics_tab_};
        for (size_t i = 0; i < tabs.size(); ++i) {
            tabs[i]->getLAF().setJustification(juce::Justification::centred);
            tabs[i]->getButton().onClick = [this, i] {
                view_ = static_cast<View>(i);
                repaintCallBackSlow();
            };
            addAndMakeVisible(tabs[i]);
        }
    }

    RightControlPanel::~RightControlPanel() {
        color_band_label_.setLookAndFeel(nullptr);
        color_status_.setLookAndFeel(nullptr);
    }

    int RightControlPanel::getIdealWidth() const {
        const auto font_size = base_.gui.getFontSize();
        const auto slider_width = getSliderWidth(font_size);
        const auto padding = getPaddingSize(font_size);

        return 3 * padding + 2 * (padding / 2) + 2 * slider_width + 2 * getButtonSize(font_size);
    }

    void RightControlPanel::resized() {
        const auto font_size = base_.gui.getFontSize();
        const auto button_height = getButtonSize(font_size);
        const auto slider_height = getSliderHeight(font_size);
        const auto padding = getPaddingSize(font_size);

        control_background_.setBounds(getLocalBounds());

        auto bound = getLocalBounds();
        bound.reduce(padding + padding / 2, padding);
        auto tabs = bound.removeFromTop(button_height);
        const auto tab_width = tabs.getWidth() / 3;
        eq_tab_.setBounds(tabs.removeFromLeft(tab_width));
        color_tab_.setBounds(tabs.removeFromLeft(tab_width));
        dynamics_tab_.setBounds(tabs);
        const auto color_bound = bound;

        {
            auto header = bound.removeFromTop(button_height);
            dynamics_power_.setBounds(header);
        }
        {
            auto temp_bound = bound.removeFromTop(button_height);
            bypass_button_.setBounds(temp_bound.removeFromLeft(button_height));
            temp_bound.removeFromLeft(padding);
            delta_button_.setBounds(temp_bound.removeFromLeft(button_height));
            temp_bound.removeFromLeft(padding);
            temp_bound.removeFromTop(padding / 2);
            mode_box_.setBounds(temp_bound);
        }

        const auto row_height = std::min(slider_height, bound.getHeight() / 2);
        const auto h_padding = (bound.getHeight() - 2 * row_height) / 4;
        {
            auto temp_bound = bound.removeFromLeft((bound.getWidth() - padding) / 2);
            temp_bound.removeFromBottom(h_padding);
            knee_slider_.setBounds(temp_bound.removeFromBottom(row_height));
            temp_bound.removeFromBottom(2 * h_padding);
            th_slider_abs_.setBounds(temp_bound.removeFromBottom(row_height));
            th_slider_band_.setBounds(th_slider_abs_.getBounds());
            th_slider_rel_.setBounds(th_slider_abs_.getBounds());
        }
        bound.removeFromLeft(padding);
        {
            auto temp_bound = bound;
            temp_bound.removeFromBottom(h_padding);
            release_slider_.setBounds(temp_bound.removeFromBottom(row_height));
            temp_bound.removeFromBottom(2 * h_padding);
            attack_slider_.setBounds(temp_bound.removeFromBottom(row_height));
        }

        const auto dragging_distance = getSliderDraggingDistance(font_size);
        th_slider_abs_.setMouseDragSensitivity(dragging_distance);
        th_slider_band_.setMouseDragSensitivity(dragging_distance);
        th_slider_rel_.setMouseDragSensitivity(dragging_distance);
        knee_slider_.setMouseDragSensitivity(dragging_distance);
        attack_slider_.setMouseDragSensitivity(dragging_distance);
        release_slider_.setMouseDragSensitivity(dragging_distance);

        auto color = color_bound;
        auto header = color.removeFromTop(button_height);
        color_band_label_.setBounds(header.removeFromLeft(header.getWidth() / 2));
        color_power_.setBounds(header);
        auto characters = color.removeFromTop(button_height);
        solid_state_button_.setBounds(characters.removeFromLeft(characters.getWidth() / 2));
        tube_button_.setBounds(characters);
        color_status_.setBounds(color.removeFromBottom(getBoxHeight(font_size)));
        auto amounts = color.withSizeKeepingCentre(color.getWidth(), std::min(color.getHeight(), slider_height));
        sat_pregain_slider_.setBounds(amounts.removeFromLeft(amounts.getWidth() / 3));
        sat_drive_slider_.setBounds(amounts.removeFromLeft(amounts.getWidth() / 2));
        sat_mix_slider_.setBounds(amounts);
        sat_pregain_slider_.setMouseDragSensitivity(dragging_distance);
        sat_drive_slider_.setMouseDragSensitivity(dragging_distance);
        sat_mix_slider_.setMouseDragSensitivity(dragging_distance);

        auto eq = color_bound;
        phase_button_.setBounds(eq.removeFromTop(button_height));
        shape_slider_.setBounds(eq.withSizeKeepingCentre(eq.getWidth(), slider_height));
        shape_slider_.setMouseDragSensitivity(dragging_distance);
    }

    void RightControlPanel::repaintCallBackSlow() {
        updater_.updateComponents();

        bool morphable = false;
        bool gain_applicable = false;
        if (const auto band = base_.getSelectedBand(); band < zlp::kBandNum) {
            const auto band_s = std::to_string(band);
            auto* ftype_ptr = p_ref_.parameters_.getRawParameterValue(zlp::PFilterType::kID + band_s);
            if (ftype_ptr != nullptr) {
                const auto ft = zlp::PFilterType::convertToFilterType(
                    std::round(ftype_ptr->load(std::memory_order::relaxed)));
                morphable = zldsp::filter::supportsShape(ft);
                gain_applicable = ft == zldsp::filter::kPeak || ft == zldsp::filter::kLowShelf
                    || ft == zldsp::filter::kHighShelf || ft == zldsp::filter::kTiltShelf
                    || ft == zldsp::filter::kFlatTilt || ft == zldsp::filter::kFlatGain;
            }
        }

        const auto show_sat = view_ == View::kColor;
        const auto show_dyn = view_ == View::kDynamics;
        const auto live = engine_ref_->load(std::memory_order::relaxed) > .5f;
        const auto phase = phase_button_.getButton().getToggleState();
        const auto dyn_on = show_dyn && !live && !phase;
        eq_tab_.getButton().setToggleState(view_ == View::kEQ, juce::dontSendNotification);
        color_tab_.getButton().setToggleState(show_sat, juce::dontSendNotification);
        dynamics_tab_.getButton().setToggleState(show_dyn, juce::dontSendNotification);
        dynamics_tab_.getButton().setButtonText(live || phase ? "Dyn (off)" : "Dynamics");
        shape_slider_.setVisible(view_ == View::kEQ);
        shape_slider_.setEnabled(morphable && !phase);
        phase_button_.setVisible(view_ == View::kEQ);
        sat_drive_slider_.setVisible(show_sat);
        sat_pregain_slider_.setVisible(show_sat);
        sat_mix_slider_.setVisible(show_sat);
        color_power_.setVisible(show_sat);
        solid_state_button_.setVisible(show_sat);
        tube_button_.setVisible(show_sat);
        color_band_label_.setVisible(show_sat);
        color_status_.setVisible(show_sat);
        if (show_sat) { updateColorControls(); }

        dynamics_power_.setVisible(show_dyn);
        dynamics_power_.setEnabled(dyn_on && gain_applicable);
        if (show_dyn) { updateDynamicsPower(); }

        bypass_button_.setVisible(dyn_on);
        delta_button_.setVisible(dyn_on);
        mode_box_.setVisible(dyn_on);
        knee_slider_.setVisible(dyn_on);
        attack_slider_.setVisible(dyn_on);
        release_slider_.setVisible(dyn_on);
        if (c_dynamic_mode_ != mode_box_.getBox().getSelectedItemIndex()) {
            c_dynamic_mode_ = mode_box_.getBox().getSelectedItemIndex();
        }
        th_slider_abs_.setVisible(dyn_on && c_dynamic_mode_ == 0);
        th_slider_band_.setVisible(dyn_on && c_dynamic_mode_ == 1);
        th_slider_rel_.setVisible(dyn_on && c_dynamic_mode_ == 2);
    }

    void RightControlPanel::updateColorControls() {
        const auto band = base_.getSelectedBand();
        if (band >= zlp::kBandNum || color_type_parameter_ == nullptr) { return; }
        const auto suffix = std::to_string(band);
        auto& parameters = p_ref_.parameters_;
        const auto on = getValue(parameters, zlp::PSatON::kID + suffix) > .5f;
        const auto tube = color_type_parameter_->getValue() > .5f;
        color_power_.getButton().setButtonText(on ? "Color: On" : "Color: Off");
        solid_state_button_.getButton().setToggleState(!tube, juce::dontSendNotification);
        tube_button_.getButton().setToggleState(tube, juce::dontSendNotification);
        for (juce::Component* control : std::array<juce::Component*, 5>{
            &solid_state_button_, &tube_button_, &sat_pregain_slider_, &sat_drive_slider_, &sat_mix_slider_}) {
            control->setEnabled(on);
            control->setAlpha(on ? 1.f : .45f);
        }
        const auto frequency = getValue(parameters, zlp::PFreq::kID + suffix);
        const auto frequency_text = frequency >= 1000.f ? juce::String(frequency / 1000.f, 1) + " kHz"
            : juce::String(juce::roundToInt(frequency)) + " Hz";
        color_band_label_.setText("Band " + juce::String(band + 1) + juce::String::fromUTF8(" \xC2\xB7 ") + frequency_text,
                                  juce::dontSendNotification);

        juce::String message;
        const auto status = getValue(parameters, zlp::PFilterStatus::kID + suffix);
        if (getValue(parameters, zlp::PBypass::kID) > .5f) {
            message = "Plug-in bypassed";
        } else if (status < .5f) {
            message = "Band inactive";
        } else if (status < 1.5f) {
            message = "Band bypassed";
        } else if (band_helper::isDeltaMonitoring(parameters)) {
            message = juce::String::fromUTF8("Delta monitoring \xE2\x80\x94 Color not heard");
        } else if (base_.getIsEditorShowing() && base_.getSoloWholeIdx() < 2 * zlp::kBandNum
                   && (base_.getSoloWholeIdx() % zlp::kBandNum) != band) {
            // Soloing this band now plays its Color; only another band's solo hides it here.
            message = juce::String::fromUTF8("Solo monitoring \xE2\x80\x94 Color not heard");
        } else if (!on) {
            message = "Turn Color on to hear saturation";
        } else if (getValue(parameters, zlp::PSatDrive::kID + suffix) <= 0.f) {
            message = juce::String::fromUTF8("No color \xE2\x80\x94 Drive 0%");
        } else if (getValue(parameters, zlp::PSatMix::kID + suffix) <= 0.f) {
            message = juce::String::fromUTF8("No color \xE2\x80\x94 Mix 0%");
        }
        color_status_.setText(message, juce::dontSendNotification);
    }

    void RightControlPanel::updateDynamicsPower() {
        const auto band = base_.getSelectedBand();
        if (band >= zlp::kBandNum) { return; }
        const auto on = getValue(p_ref_.parameters_, zlp::PDynamicON::kID + std::to_string(band)) > .5f;
        dynamics_power_.getButton().setButtonText(on ? "Dynamics: On" : "Dynamics: Off");
    }

    void RightControlPanel::updateBand() {
        if (base_.getSelectedBand() < zlp::kBandNum) {
            const auto band_s = std::to_string(base_.getSelectedBand());
            dynamics_power_attachment_ = std::make_unique<zlgui::attachment::ButtonAttachment<true>>(
                dynamics_power_.getButton(), p_ref_.parameters_, zlp::PDynamicON::kID + band_s, updater_,
                juce::dontSendNotification);
            dynamics_power_.getButton().setComponentID(zlp::PDynamicON::kID + band_s);
            bypass_attachment_ = std::make_unique<zlgui::attachment::ButtonAttachment<true>>(
                bypass_button_.getButton(), p_ref_.parameters_, zlp::PDynamicBypass::kID + band_s, updater_);
            delta_attachment_ = std::make_unique<zlgui::attachment::ButtonAttachment<true>>(
                delta_button_.getButton(), p_ref_.parameters_, zlp::PDynamicDelta::kID + band_s, updater_);
            mode_attachment_ = std::make_unique<zlgui::attachment::ComboBoxAttachment<true>>(
                mode_box_.getBox(), p_ref_.parameters_, zlp::PDynamicMode::kID + band_s, updater_);
            th_attachment_abs_ = std::make_unique<zlgui::attachment::SliderAttachment<true>>(
                th_slider_abs_.getSlider(), p_ref_.parameters_, zlp::PThresholdAbs::kID + band_s, updater_);
            th_slider_abs_.setComponentID(zlp::PThresholdAbs::kID + band_s);
            th_attachment_band_ = std::make_unique<zlgui::attachment::SliderAttachment<true>>(
                th_slider_band_.getSlider(), p_ref_.parameters_, zlp::PThresholdBand::kID + band_s, updater_);
            th_slider_band_.setComponentID(zlp::PThresholdBand::kID + band_s);
            th_attachment_rel_ = std::make_unique<zlgui::attachment::SliderAttachment<true>>(
                th_slider_rel_.getSlider(), p_ref_.parameters_, zlp::PThresholdRel::kID + band_s, updater_);
            th_slider_rel_.setComponentID(zlp::PThresholdRel::kID + band_s);
            knee_attachment_ = std::make_unique<zlgui::attachment::SliderAttachment<true>>(
                knee_slider_.getSlider(), p_ref_.parameters_, zlp::PKneeW::kID + band_s, updater_);
            knee_slider_.setComponentID(zlp::PKneeW::kID + band_s);
            attack_attachment_ = std::make_unique<zlgui::attachment::SliderAttachment<true>>(
                attack_slider_.getSlider(), p_ref_.parameters_, zlp::PAttack::kID + band_s, updater_);
            attack_slider_.setComponentID(zlp::PAttack::kID + band_s);
            release_attachment_ = std::make_unique<zlgui::attachment::SliderAttachment<true>>(
                release_slider_.getSlider(), p_ref_.parameters_, zlp::PRelease::kID + band_s, updater_);
            release_slider_.setComponentID(zlp::PRelease::kID + band_s);
            sat_drive_attachment_ = std::make_unique<zlgui::attachment::SliderAttachment<true>>(
                sat_drive_slider_.getSlider(), p_ref_.parameters_, zlp::PSatDrive::kID + band_s, updater_);
            sat_drive_slider_.setComponentID(zlp::PSatDrive::kID + band_s);
            sat_pregain_attachment_ = std::make_unique<zlgui::attachment::SliderAttachment<true>>(
                sat_pregain_slider_.getSlider(), p_ref_.parameters_, zlp::PSatPreGain::kID + band_s, updater_);
            sat_pregain_slider_.setComponentID(zlp::PSatPreGain::kID + band_s);
            sat_mix_attachment_ = std::make_unique<zlgui::attachment::SliderAttachment<true>>(
                sat_mix_slider_.getSlider(), p_ref_.parameters_, zlp::PSatMix::kID + band_s, updater_);
            sat_mix_slider_.setComponentID(zlp::PSatMix::kID + band_s);
            color_power_attachment_ = std::make_unique<zlgui::attachment::ButtonAttachment<true>>(
                color_power_.getButton(), p_ref_.parameters_, zlp::PSatON::kID + band_s, updater_, juce::dontSendNotification);
            color_power_.getButton().setComponentID(zlp::PSatON::kID + band_s);
            color_type_parameter_ = p_ref_.parameters_.getParameter(zlp::PSatType::kID + band_s);
            solid_state_button_.getButton().setComponentID(zlp::PSatType::kID + band_s);
            tube_button_.getButton().setComponentID(zlp::PSatType::kID + band_s);
            shape_attachment_ = std::make_unique<zlgui::attachment::SliderAttachment<true>>(
                shape_slider_.getSlider(), p_ref_.parameters_, zlp::PShape::kID + band_s, updater_);
            shape_slider_.setComponentID(zlp::PShape::kID + band_s);
            phase_attachment_ = std::make_unique<zlgui::attachment::ButtonAttachment<true>>(
                phase_button_.getButton(), p_ref_.parameters_, zlp::PVariPhase::kID + band_s, updater_,
                juce::dontSendNotification);
            phase_button_.getButton().setComponentID(zlp::PVariPhase::kID + band_s);
        } else {
            dynamics_power_attachment_.reset();
            bypass_attachment_.reset();
            delta_attachment_.reset();
            mode_attachment_.reset();
            th_attachment_abs_.reset();
            th_attachment_band_.reset();
            th_attachment_rel_.reset();
            knee_attachment_.reset();
            attack_attachment_.reset();
            release_attachment_.reset();
            sat_drive_attachment_.reset();
            sat_pregain_attachment_.reset();
            sat_mix_attachment_.reset();
            color_power_attachment_.reset();
            color_type_parameter_ = nullptr;
            shape_attachment_.reset();
            phase_attachment_.reset();
        }
    }
}
