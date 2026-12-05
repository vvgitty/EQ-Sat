// Copyright (C) 2026 - zsliu98
// This file is part of ZLSpectrumEqualizer
//
// ZLSpectrumEqualizer is free software: you can redistribute it and/or modify it under the terms of the GNU Affero General Public License Version 3 as published by the Free Software Foundation.
//
// ZLSpectrumEqualizer is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License along with ZLSpectrumEqualizer. If not, see <https://www.gnu.org/licenses/>.

#include "top_panel.hpp"
#include "BinaryData.h"
#include "../../state/window_size.hpp"

namespace zlpanel {
    TopPanel::TopPanel(PluginProcessor& p, zlgui::UIState& base,
                       const multilingual::TooltipHelper& tooltip_helper) :
        p_ref_(p), base_(base), updater_(),
        logo_panel_(p, base, tooltip_helper),
        output_label_(p, base, tooltip_helper),
        analyzer_label_(p, base, tooltip_helper),
        spec_setting_label_(p, base, tooltip_helper),
        preset_button_(base.gui,
                       juce::Drawable::createFromImageData(
                           BinaryData::collections_bookmark_svg, BinaryData::collections_bookmark_svgSize),
                       false, tooltip_helper.getToolTipText(multilingual::kPresetOpen)),
        bypass_button_(base.gui,
                       juce::Drawable::createFromImageData(BinaryData::bypass_svg, BinaryData::bypass_svgSize),
                       true, tooltip_helper.getToolTipText(multilingual::kBypass)),
        bypass_attach_(bypass_button_.getButton(), p.parameters_, zlp::PBypass::kID, updater_),
        ab_button_(base.gui, "A", "Switch A/B settings. The first click copies A to B. Comparison slots last until the editor is closed."),
        ab_match_button_(base.gui, "Match", "Match the processed signal to the input for A/B and bypass comparisons. Allow a few seconds after changing settings."),
        size_button_(base.gui, "Size", "Resize the entire plug-in window"),
        ext_button_(base.gui,
                    juce::Drawable::createFromImageData(
                        BinaryData::external_side_svg, BinaryData::external_side_svgSize),
                    true, tooltip_helper.getToolTipText(multilingual::kExternalSideChain)),
        ext_attach_(ext_button_.getButton(), p.parameters_, zlp::PExtSide::kID, updater_) {
        logo_panel_.setBufferedToImage(true);
        addAndMakeVisible(logo_panel_);

        output_label_.setBufferedToImage(true);
        addAndMakeVisible(output_label_);

        analyzer_label_.setBufferedToImage(true);
        addAndMakeVisible(analyzer_label_);

        addAndMakeVisible(spec_setting_label_);

        bypass_button_.setImageAlpha(1.f, 1.f, .5f, .75f);
        bypass_button_.setBufferedToImage(true);
        addAndMakeVisible(bypass_button_);
        ab_button_.getLAF().setJustification(juce::Justification::centred);
        ab_button_.getButton().onClick = [this] {
            auto current = p_ref_.parameters_.copyState();
            if (alternate_parameters_.isValid()) {
                // Comparison swaps the EQ, not the host's latency or bypass state.
                for (auto state : alternate_parameters_) {
                    const auto id = state["id"].toString();
                    if (id == zlp::PEngineMode::kID || id == zlp::PSpecResolution::kID || id == zlp::PBypass::kID) {
                        state.setProperty("value", p_ref_.parameters_.getRawParameterValue(id)->load(std::memory_order::relaxed), nullptr);
                    }
                }
                p_ref_.parameters_.replaceState(alternate_parameters_);
            }
            alternate_parameters_ = std::move(current);
            slot_b_ = !slot_b_;
            ab_button_.getButton().setButtonText(slot_b_ ? "B" : "A");
            ab_button_.getButton().setToggleState(slot_b_, juce::dontSendNotification);
            p_ref_.getController().resetABMatch();
        };
        addAndMakeVisible(ab_button_);
        ab_match_button_.getLAF().setJustification(juce::Justification::centred);
        ab_match_button_.getButton().setClickingTogglesState(true);
        ab_match_button_.getButton().setToggleState(p_ref_.getController().getABMatch(), juce::dontSendNotification);
        ab_match_button_.getButton().onClick = [this] {
            p_ref_.getController().setABMatch(ab_match_button_.getButton().getToggleState());
        };
        addAndMakeVisible(ab_match_button_);
        size_button_.getLAF().setJustification(juce::Justification::centred);
        size_button_.getButton().setTitle("Plug-in window size");
        size_button_.getButton().onClick = [this] { showSizeMenu(); };
        addAndMakeVisible(size_button_);

        preset_button_.setImageAlpha(.5f, .75f);
        preset_button_.setBufferedToImage(true);
        preset_button_.getButton().setTitle("Open preset browser");
        preset_button_.getButton().onClick = [this]() {
            const auto preset_open = static_cast<float>(base_.getPanelProperty(zlgui::PanelSettingIdx::kPresetBrowser));
            base_.setPanelProperty(zlgui::PanelSettingIdx::kPresetBrowser, preset_open < .5f ? 1.f : 0.f);
        };
        addAndMakeVisible(preset_button_);

        ext_button_.getButton().onClick = [this]() {
            if (ext_button_.getToggleState()) {
                auto* para = p_ref_.parameters_NA_.getParameter(zlstate::PFFTSideON::kID);
                updateValue(para, 1.f);
            }
        };
        ext_button_.setImageAlpha(.5f, .75f, 1.f, 1.f);
        ext_button_.setBufferedToImage(true);
        addAndMakeVisible(ext_button_);

        setInterceptsMouseClicks(false, true);
    }

    void TopPanel::paint(juce::Graphics& g) {
        const auto bound = getLocalBounds().toFloat();
        juce::ColourGradient gradient;
        gradient.point1 = bound.getTopLeft();
        gradient.point2 = bound.getBottomLeft();
        gradient.addColour(0.0, base_.gui.getBackgroundColour().withAlpha(1.f));
        gradient.addColour(1.0, juce::Colours::transparentBlack);
        g.setGradientFill(gradient);
        g.fillRect(bound);

        const auto scale_bound = bound.withLeft(bound.getRight() - scale_gradient_width_);
        const juce::ColourGradient scale_gradient(base_.gui.getBackgroundColour().withAlpha(0.f),
                                                  scale_bound.getTopLeft(),
                                                  base_.gui.getBackgroundColour().withAlpha(1.f),
                                                  scale_bound.getTopRight(), false);
        g.setGradientFill(scale_gradient);
        g.fillRect(scale_bound);
    }

    void TopPanel::setScaleGradientWidth(const float width) {
        if (!juce::exactlyEqual(scale_gradient_width_, width)) {
            scale_gradient_width_ = width;
            repaint();
        }
    }

    int TopPanel::getIdealHeight() const {
        const auto font_size = base_.gui.getFontSize();
        return getTopPanelHeight(font_size);
    }

    void TopPanel::resized() {
        const auto font_size = base_.gui.getFontSize();
        const auto padding = getPaddingSize(font_size);
        const auto slider_width = getSliderWidth(font_size);

        auto bound = getLocalBounds();
        bound.reduce(padding / 2, padding / 2);

        logo_panel_.setBounds(bound.removeFromLeft(bound.getHeight() * 2 + padding));
        bound.removeFromLeft(padding);

        bypass_button_.setBounds(bound.removeFromRight(bound.getHeight()));
        bound.removeFromRight(padding);
        ext_button_.setBounds(bound.removeFromRight(bound.getHeight()));
        ab_match_button_.setBounds(bound.removeFromRight(2 * bound.getHeight()));
        ab_button_.setBounds(bound.removeFromRight(bound.getHeight()));
        size_button_.setBounds(bound.removeFromRight(2 * bound.getHeight()));
        {
            const auto left_pad = bound.getX();
            const auto t_width = 6 * padding + 3 * (slider_width / 2) - left_pad;
            bound.removeFromLeft(padding);
            preset_button_.setBounds(bound.removeFromLeft(bound.getHeight()));
            preset_button_.getButton().setEdgeIndent(static_cast<int>(std::round(font_size * .15f)));
            bound.removeFromLeft(padding);
            analyzer_label_.setBounds(bound.getX(), 0, t_width, getHeight());
            bound.removeFromLeft(t_width);
        }
        {
            const auto t_width = std::min(bound.getWidth(), 3 * padding + 2 * slider_width);
            output_label_.setBounds(bound.getRight() - t_width, 0, t_width, getHeight());
            bound.removeFromRight(t_width);
        }
        {
            spec_setting_label_.setBounds(bound.reduced(0, padding / 2));
        }
    }

    void TopPanel::repaintCallbackSlow() {
        output_label_.repaintCallbackSlow();
        spec_setting_label_.repaintCallbackSlow();
        updater_.updateComponents();
    }

    void TopPanel::showSizeMenu() {
        auto* editor = findParentComponentOfClass<juce::AudioProcessorEditor>();
        const auto* display = editor != nullptr && editor->isShowing()
            ? juce::Desktop::getInstance().getDisplays().getDisplayForRect(editor->getScreenBounds()) : nullptr;
        const auto screen = display != nullptr ? display->userBounds.toNearestInt() : juce::Rectangle<int>{};
        juce::PopupMenu menu;
        for (int percent : zlstate::kWindowScalePresets) {
            const auto size = zlstate::getWindowPresetSize(percent);
            const auto fits = screen.isEmpty() || (size.x <= screen.getWidth() && size.y <= screen.getHeight());
            const auto selected = editor != nullptr && editor->getWidth() == size.x && editor->getHeight() == size.y;
            menu.addItem(percent, juce::String(percent) + "%", fits || percent == 100, selected);
        }
        const juce::Component::SafePointer<TopPanel> panel(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&size_button_.getButton()), [panel](int percent) {
            if (panel != nullptr && percent != 0 && panel->onSizeSelected) { panel->onSizeSelected(percent); }
        });
    }
}
