#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace hachi
{
struct Palette
{
    static juce::Colour background;
    static juce::Colour base;
    static juce::Colour panel;
    static juce::Colour panelRaised;
    static juce::Colour button;
    static juce::Colour buttonHover;
    static juce::Colour border;
    static juce::Colour graphBackground;
    static juce::Colour clipBackground;
    static juce::Colour grid;
    static juce::Colour beatGrid;
    static juce::Colour accent;
    static juce::Colour accentLight;
    static juce::Colour noteFill;
    static juce::Colour noteLight;
    static juce::Colour noteEdge;
    static juce::Colour pitchLine;
    static juce::Colour playhead;
    static juce::Colour text;
    static juce::Colour textMuted;
    static juce::Colour scrollThumb;
    static juce::Colour heading;
    static juce::Colour selection;
    static juce::Colour primaryButton;
    static juce::Colour warning;
    // One definition of "this palette draws on a light surface". A component
    // that has to choose a dark or a light drawing role asks this; comparing
    // Palette::background against one literal colour made the answer depend on
    // that exact value, so any other light theme silently fell back to the dark
    // roles. Derived from the palette's perceived brightness, the same rule the
    // theme-independent components already used.
    [[nodiscard]] static bool isLight();
    // HACHI_UI_PALETTE_WARNING=0 restores the hard-coded alarm colour each site
    // used before it adopted Palette::warning.
    [[nodiscard]] static bool warningTokenEnabled();
    // The warning token where it is readable on `backgroundColour`, otherwise
    // the palette's readable text colour there: warning text must stay legible
    // on a light surface, where the yellow token is not.
    [[nodiscard]] static juce::Colour warningInk(juce::Colour backgroundColour);
    // Opaque WCAG sRGB contrast, compositing translucent colours over base.
    [[nodiscard]] static double contrastRatio(juce::Colour foreground, juce::Colour background);
    // Prefer semantic text (muted when requested), then a >=4.5:1 fallback.
    [[nodiscard]] static juce::Colour contrastingText(juce::Colour background, bool muted = false);
    [[nodiscard]] static juce::Colour trackColour(std::size_t index);
    static void applyTheme(const juce::String& theme, juce::Colour accentColour,
                           juce::Colour accentLightColour, juce::Colour noteColour);
};

// The type scale and the few fixed distances more than one component draws
// with. Before this, each component picked its own size and the track header
// read its level off a 8 pt font -- a size that a high-DPI window renders as a
// smear. A component asks here instead of choosing a number, so "how big is
// small text" has one answer.
//
// HACHI_UI_TYPE_TOKENS=0 restores the per-site literals (8 / 9 / 10 pt);
// HACHI_UI_METRICS_GEOMETRY=0 restores the un-measured 128 x 20 banner pill.
//
// It sits in hachi::ui because the material planner already owns a hachi::
// native_auto_material::Metrics and a smoke test pulls both into one namespace.
namespace ui
{
struct Metrics
{
    // Type scale, in JUCE logical points.
    static constexpr float tiny = 10.0f;   // meter readout; was 8
    static constexpr float small = 11.0f;  // captions, note labels; was 10
    static constexpr float body = 13.0f;   // track name, inline editors
    static constexpr float title = 15.0f;  // section titles
    // Spacing and fixed geometry shared by more than one component.
    static constexpr float textPadding = 10.0f;    // each side of a measured pill
    static constexpr float compactInsetX = 2.0f;   // footer button inset
    static constexpr float compactInsetY = 3.0f;
    static constexpr float bannerHeight = 20.0f;   // waveform banner pill
    static constexpr float bannerMargin = 8.0f;    // pill distance from the edge
    static constexpr float meterRailWidth = 28.0f; // track level meter rail

    // The old 8 pt level readout, or the readable floor.
    [[nodiscard]] static float tinyFont();
    // The old 9 pt small labels (pan readout, editor captions).
    [[nodiscard]] static float captionFont();
    // The old 10 pt captions and in-note labels.
    [[nodiscard]] static float smallFont();
    // False only under HACHI_UI_TYPE_TOKENS=0.
    [[nodiscard]] static bool typeTokensEnabled();
    // False only under HACHI_UI_METRICS_GEOMETRY=0: the banner pill goes back to
    // a fixed 128-pixel box that cannot grow with a longer translation.
    [[nodiscard]] static bool geometryTokensEnabled();
    // Text that has to fit a box: never taller than the box it is drawn in, and
    // never above the small step. oldFloor/oldCeiling reproduce the exact
    // literal clamp each site used when HACHI_UI_TYPE_TOKENS=0.
    [[nodiscard]] static float fittedFontHeight(float boxHeight, float oldFloor, float oldCeiling);
};
}

class HachiLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    HachiLookAndFeel();
    void refreshColours();
    void drawAlertBox(juce::Graphics&, juce::AlertWindow&, const juce::Rectangle<int>&,
                      juce::TextLayout&) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&,
                              bool highlighted, bool down) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;
    void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    void drawLabel(juce::Graphics&, juce::Label&) override;
    void drawPopupMenuItem(juce::Graphics&, const juce::Rectangle<int>&, bool separator,
                           bool active, bool highlighted, bool ticked, bool submenu,
                           const juce::String&, const juce::String&, const juce::Drawable*,
                           const juce::Colour*) override;
    void drawComboBox(juce::Graphics&, int width, int height, bool down,
                      int, int, int, int, juce::ComboBox&) override;
    // The chevron a combo box wears, so a button that opens a menu can wear
    // the same one.  One definition: two hand-drawn arrows that are meant to
    // match will not stay matched.
    static void drawDropdownArrow(juce::Graphics&, juce::Rectangle<int> bounds);
    // How much room on the right the arrow needs, for anything laying out
    // text beside it.
    static constexpr int dropdownArrowWidth = 18;
};
}
