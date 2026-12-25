// Every number that decides how ink feels and looks. Change them here and rebuild.
// "px" are screen pixels while drawing, so writing feels the same at every zoom level.
#pragma once
#include "Model.h"

namespace wb::tuning {

// ---- Width -------------------------------------------------------------------------------------
// Line width = pen thickness x factor. Pressure 0 gives min, 0.5 gives exactly 1, full pressure gives max.
// max must not be larger than maxWidthFactor() in src/core/Model.cpp.
struct WidthRange { double min, max; };
inline constexpr WidthRange PenWidth{0.6, 1.4};
inline constexpr WidthRange InkWidth{0.25, 1.8};
inline constexpr WidthRange PencilWidth{0.7, 1.3};
inline constexpr WidthRange HighlighterWidth{1.0, 1.0};  // like OneNote: pressure changes nothing

// Bends the pressure curve. 1 = straight. Larger: light pressure stays thin for longer. Smaller: widens sooner.
inline constexpr double PressureGamma = 1.0;

// ---- Steadiness (One Euro filter) ----------------------------------------------------------------
// How strongly a slow pen is steadied, in Hz. Smaller = steadier, but slow lines trail behind more.
inline constexpr double FilterMinCutoff = 3.0;
// How quickly steadying is given up as the pen gets faster, in Hz per px/s. Larger = less lag, more jitter.
inline constexpr double FilterBeta = 0.06;
// Smoothing of the measured speed itself, in Hz.
inline constexpr double FilterSpeedCutoff = 10.0;
// Smoothing of pressure, in seconds. Larger = calmer width, slower reaction.
inline constexpr double PressureSmoothing = 0.010;

// ---- Smoothing behind the pen --------------------------------------------------------------------
// Points just behind the tip are averaged with their neighbours on both sides, which adds no lag.
// Wide is used where it moves the line by less than SmoothSmall px, narrow where it moves it by more
// than SmoothLarge px (corners and small letters), and a mixture in between.
inline constexpr double SmoothWideTime = 0.018, SmoothWidePx = 3.0;     // seconds, px
inline constexpr double SmoothNarrowTime = 0.005, SmoothNarrowPx = 0.8;
inline constexpr double SmoothSmall = 0.3, SmoothLarge = 0.8;           // px
inline constexpr int SmoothMaxNeighbours = 16;                          // on each side

// Movements smaller than this do not add a point, in px.
inline constexpr double MinStep = 0.25;
// The visible tip follows the real pen when the filter is further behind than Far px, and the filter
// when it is closer than Near px, so that a resting pen does not tremble.
inline constexpr double TipNear = 0.5, TipFar = 2.0;

// ---- Curve ---------------------------------------------------------------------------------------
inline constexpr double CurveError = 0.15;      // largest distance between curve and stored points, px
inline constexpr double SimplifyError = 0.1;    // largest change when a finished line is simplified, px
inline constexpr double MaxPointGap = 48;       // stored points are never further apart, px

// ---- Prediction ----------------------------------------------------------------------------------
inline constexpr double PredictTime = 0.012;    // how far ahead, in seconds. 0 switches it off
inline constexpr double PredictMaxPx = 40;      // never further than this
inline constexpr double PredictMinSpeed = 80;   // px/s; a slower pen needs no prediction
inline constexpr double PredictSlowing = 0.7;   // none if the speed fell below this share of the earlier speed
inline constexpr double PredictTurn = 0.8;      // none in sharp turns (cosine of the angle)

// ---- Texture "Ink" -------------------------------------------------------------------------------
inline constexpr double InkSpeedLow = 250;      // px/s; below this, speed has no effect
inline constexpr double InkSpeedHigh = 3000;    // px/s; from here on the full effect
inline constexpr double InkSpeedEffect = 0.55;  // share of the pressure taken away at full speed
inline constexpr double InkTaper = 2.0;         // length of the thin ends, as a multiple of the thickness
inline constexpr double InkTaperMaxPx = 60;     // but never longer than this
inline constexpr double InkTaperShare = 0.35;   // nor than this share of the line

// ---- Pencil grain in exports ---------------------------------------------------------------------
inline constexpr double GrainGrid = 0.25;       // finest grid, board units. The grain's details are about 0.4

// ---- Dashed and dotted lines of shapes ------------------------------------------------------------
// Visible lengths as a multiple of the thickness, but at least so many board units. They are stretched a little so that
// they fit the line evenly, and corners are always covered.
inline constexpr double DashLength = 3, DashLeast = 8, DashGap = 2, DashGapLeast = 5;
inline constexpr double DotGap = 1.2, DotGapLeast = 3;
inline constexpr double DashCorner = 0.5;       // a turn sharper than this is a corner, radians
inline constexpr int MaxDashes = 1000;          // of one shape; longer lines get longer dashes

// ---- Erasing -------------------------------------------------------------------------------------
inline constexpr double MinPieceArea = 0.5;     // smaller leftovers disappear, square units
inline constexpr qsizetype MaxPiecePoints = 20000;

inline constexpr WidthRange widthRange(Texture t) {
    switch (t) {
    case Texture::Pen: return PenWidth;
    case Texture::Ink: return InkWidth;
    case Texture::Pencil: return PencilWidth;
    case Texture::Highlighter: return HighlighterWidth;
    }
    return PenWidth;
}

}  // namespace wb::tuning
