# ZL Spectrum Equalizer

LICENSE and CODE are available at [https://github.com/ZL-Audio/ZLSpectrumEqualizer](https://github.com/ZL-Audio/ZLSpectrumEqualizer)

# Changelog

## Unreleased

### New Features

- add parallel per-band saturation with Drive, Mix, and a Solid-State / Tube switch
- add EQ, Color, and Dynamics views and a six-slot quick-create strip that defaults to four tone bands plus HP/LP
- add continuous bell/shelf Shape, cutoff resonance for HP/LP, and per-band Vari-Phase
- add an optional zero-reported-latency Live engine for static EQ and color alongside the Spectral engine
- add temporary A/B setting slots and input-referenced loudness matching
- add an offline processor render and state regression suite
- show Color power, character, amount and monitoring status together, with Color badges in the band strip
- add window-size presets and a higher-contrast resize grip

### Changes

- reduce the default band count from 24 to 6 (set `ZL_EQ_BAND_NUM` to change); projects saved with more bands will drop the extra bands
- retire the prototype Odd/Even control; its parameter slot is retained but no longer affects audio
- start newly created bands at 30% Drive with Color off, without changing saved projects

### Bug Fixes

- keep HP/LP color inside the passband and honor Mid/Side routing
- match morphed dynamic targets to the audio response and reset color and Shape when deleting a band
- handle mono host blocks larger than the prepared size without reallocating on the audio thread
- fill missing saved-state parameters with defaults when loading older sessions and presets

## 0.1.2

### Bug Fixes

- fix resetting `Control` and `Other` UI settings
- fix potential crashes when closing the plugin with the color picker open
- fix automatically keyboard focus grabbing
- fix incorrect display of slider values near zero

### New Features

- add a piano roll with note snapping and double-click band creation
- add optional frequency, gain, and note readouts
- add input/output peak meters
- add output channel selection: `Stereo`, `Left`, `Right`, `Mid`, and `Side`
- add a `Shift` shortcut to lock/unlock FFT freeze when freeze mode is enabled

### Improvements

- improve FFT performance and display stability
- improve automatic FFT freeze behavior

### Others

- raise the minimum supported macOS version to macOS 12

## 0.1.1

Bug fixes

- fix Linux combobox & text editor interaction issue

New Features

- add customized combobox alignment
- add customized FFT quality

Other Changes

- change the default FFT quality to `Normal` to prevent lags

## 0.1.0

BREAKING CHANGES

- fix incorrect fresh rate reported by internal refresh handler
    - you may notice the FFT analyzer decays in a different speed after the fix
    - you may need to re-adjust FFT `Speed` in UI settings

Bug fixes

- fix preset folder permission issue on macOS
- fix floating window position when dynamic is ON
- fix solo shortcuts regarding right-click

New Features

- add `Flat Gain` filter type
- add gain adjustment during solo
    - to fix the gain as zero, press `Ctrl/Command` during right-click dragging
- add FFT decibel scale maximum selection

Other Changes

- change filter close button to trash icon
- improve FFT analyzer precision

## 0.0.3

Bug fixes

- fix unresponsive Linux UI
- fix incorrect static gain compensation when stereo mode changes
- fix external side-chain button may not get updated display
- fix dynamic curve display beyond Nyquist
- fix potential race condition for FFT collision colour
- fix potential redundant value notification of sliders/buttons/comboboxes
- fix potential lagging caused by UI resizing

New Features

- add built-in preset manager (very early stage)

Other Changes

- adjust UI setting panel
  - remove import/export functions
  - add reveal folder button
- adjust combobox UI


## 0.0.2

BREAKING CHANGES

- fix the `Relative` dynamic mode
- use separate sensitivity controls for sliders/draggers

Bug fixes

- fix slider value editor display

New Features

- add dynamic delta (per band)

Improvements

- improve DSP performance (slightly)


## 0.0.1

- first version
