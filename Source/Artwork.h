#pragma once

#include <JuceHeader.h>

// Original artwork in design coordinates. Paths are embedded so both Projucer
// and CMake builds render the same marks at any display scale.
namespace Artwork
{
inline const auto siren = juce::Drawable::parseSVGPath (
    "M31 0 H5 L0 5 V10 L4 14 H23 V17 H0 V23 H26 L31 18 V13 L27 9 H8 V6 H31 Z "
    "M35 0 H43 V23 H35 Z "
    "M47 0 H74 L78 4 V11 L74 15 H71 L80 23 H69 L59 10 H70 V6 H55 V23 H47 Z "
    "M82 0 H111 V6 H90 V9 H109 V14 H90 V17 H111 V23 H82 Z "
    "M115 23 V0 H123 L139 14 V0 H147 V23 H139 L123 9 V23 Z");
inline const auto xMark = juce::Drawable::parseSVGPath (
    "M148 0 H159 L168 8 L177 0 H188 L174 11.5 L188 23 H177 L168 15 L159 23 H148 L162 11.5 Z");

inline void wordmark (juce::Graphics& g, float x, float y, juce::Colour accent)
{
    const auto transform = juce::AffineTransform::shear (-0.22f, 0).translated (x + 5, y);
    g.setColour (juce::Colour (0xfff4f8ff));
    g.fillPath (siren, transform);
    g.setColour (accent);
    g.fillPath (xMark, transform);
}

inline void solar (juce::Graphics& g, float x, float y)
{
    for (int i = -3; i <= 3; ++i)
    {
        auto r = std::sqrt (121.0f - float (9 * i * i));
        g.fillRect (x - r, y + float (3 * i) - 0.85f, r * 2.0f, 1.7f);
    }
}

// Line art on 32 x 24 units. The three characters use a plate stack,
// a reel-to-reel deck and a folded, isometric enclosure.
inline const auto plate = juce::Drawable::parseSVGPath (
    "M2 8 L16 1 L30 8 L16 15 Z M2 12 L16 19 L30 12 M2 16 L16 23 L30 16");
inline const auto vintage = juce::Drawable::parseSVGPath (
    "M15 9 A6.5 6.5 0 1 1 2 9 A6.5 6.5 0 1 1 15 9 Z "
    "M30 9 A6.5 6.5 0 1 1 17 9 A6.5 6.5 0 1 1 30 9 Z "
    "M8 9 H9 M23 9 H24 M3.5 13 L11 21 H21 L28.5 13 M15 17 H17");
inline const auto modern = juce::Drawable::parseSVGPath (
    "M1 12 L8 5 L15 12 L8 19 Z M9 12 L18 3 L27 12 L18 21 Z M17 12 L24 5 L31 12 L24 19 Z");
inline const auto envelope = juce::Drawable::parseSVGPath (
    "M1 20 V3 M6 20 V6 M11 20 V10 M16 20 V13 M21 20 V16 M26 20 V18");
inline const auto scope = juce::Drawable::parseSVGPath ("M1 12 H7 L11 3 L17 21 L21 12 H29");
inline const auto power = juce::Drawable::parseSVGPath (
    "M16 1 V11 M11 4 A10 10 0 1 0 21 4");

inline void stroke (juce::Graphics& g, const juce::Path& icon, float x, float y, float scale, float weight)
{
    g.strokePath (icon, juce::PathStrokeType (weight, juce::PathStrokeType::curved,
                                                juce::PathStrokeType::rounded),
                  juce::AffineTransform::scale (scale).translated (x - 16 * scale, y - 12 * scale));
}

// Preserve the original SirenX North Star including its gold core and eight rays.
inline void drawNorthStar(juce::Graphics& g, float x, float y, float size)
{
    // Soft yellow color palette
    juce::Colour centerColor = juce::Colours::white;
    juce::Colour coreColor = juce::Colour(0xFFFFFFA0); // Light yellow
    juce::Colour rayColor = juce::Colour(0xFFFFD700);  // Gold
    juce::Colour glowColor = juce::Colours::orange;

    // 1. Central Glow
    {
        juce::ColourGradient glowGrad(coreColor.withAlpha(0.6f), x, y,
                                      glowColor.withAlpha(0.0f), x, y - size, true);
        g.setGradientFill(glowGrad);
        g.fillEllipse(x - size, y - size, size * 2.0f, size * 2.0f);
    }

    // 2. Main Rays (Cardinal)
    // We draw them as long diamonds for 3D effect
    auto drawRay = [&](float angle, float length, float width)
    {
        juce::Path ray;
        ray.startNewSubPath(x, y);

        // Create a diamond shape for the ray
        // Project points based on angle
        float tipX = x + std::cos(angle) * length;
        float tipY = y + std::sin(angle) * length;

        float perpAngle = angle + juce::MathConstants<float>::halfPi;
        float sideX1 = x + std::cos(perpAngle) * width;
        float sideY1 = y + std::sin(perpAngle) * width;
        float sideX2 = x - std::cos(perpAngle) * width;
        float sideY2 = y - std::sin(perpAngle) * width;

        ray.startNewSubPath(sideX1, sideY1);
        ray.lineTo(tipX, tipY);
        ray.lineTo(sideX2, sideY2);
        ray.lineTo(x, y); // Back to center (but center is covered by core)
        ray.closeSubPath();

        juce::ColourGradient rayGrad(centerColor, x, y,
                                     rayColor.withAlpha(0.0f), tipX, tipY, false);
        g.setGradientFill(rayGrad);
        g.fillPath(ray);
    };

    float mainLen = size * 1.8f;
    float mainWidth = size * 0.25f;

    drawRay(0.0f, mainLen, mainWidth); // Right
    drawRay(juce::MathConstants<float>::pi, mainLen, mainWidth); // Left
    drawRay(juce::MathConstants<float>::halfPi, mainLen, mainWidth); // Down
    drawRay(-juce::MathConstants<float>::halfPi, mainLen, mainWidth); // Up

    // 3. Diagonal Rays
    float diagLen = size * 0.9f;
    float diagWidth = size * 0.15f;
    float quarterPi = juce::MathConstants<float>::pi * 0.25f;

    drawRay(quarterPi, diagLen, diagWidth);
    drawRay(quarterPi * 3.0f, diagLen, diagWidth);
    drawRay(quarterPi * 5.0f, diagLen, diagWidth);
    drawRay(quarterPi * 7.0f, diagLen, diagWidth);

    // 4. Central Core (3D Diamond/Gem)
    float coreSize = size * 0.35f;
    juce::Path core;
    core.addStar(juce::Point<float>(x, y), 4, coreSize * 0.5f, coreSize);

    juce::ColourGradient coreGrad(centerColor, x - coreSize * 0.2f, y - coreSize * 0.2f,
                                  rayColor, x + coreSize * 0.2f, y + coreSize * 0.2f, true);
    g.setGradientFill(coreGrad);
    g.fillPath(core);

    // Highlight on core
    g.setColour(juce::Colours::white.withAlpha(0.8f));
    g.fillEllipse(x - coreSize * 0.2f, y - coreSize * 0.2f, coreSize * 0.3f, coreSize * 0.3f);
}
}
