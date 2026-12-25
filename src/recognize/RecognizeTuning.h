// Every limit of shape detection and scribble to erase.
// "Size" is the diagonal of the drawing's upright box, so that all limits work at any zoom.
#pragma once
#include <QtGlobal>

namespace wb::tuning {

// ---- Holding the pen still (screen pixels, microseconds)
inline constexpr double HoldRadius = 3;            // the pen counts as still within this distance of its average position
inline constexpr qint64 HoldTimeUs = 500'000;      // how long it has to be still
inline constexpr double HoldMinTravel = 24;        // the line has to be at least this long before
inline constexpr double HoldTravelStep = 2;        // smaller movements are trembling and do not add to the length

// ---- Preparing the line
inline constexpr int Samples = 64;                 // evenly spaced points used for fitting
inline constexpr double MinSize = 4;               // smaller drawings are never shapes (same as MinObjectSize)
inline constexpr double TailRadius = 0.025;        // of the size: trembling at the end is reduced to one point
inline constexpr int TailPoints = 12;              // their average is the end of the line
inline constexpr double HookLength = 0.05;         // of the length: longest hook removed at the start or end
inline constexpr double HookMin = 0.006;           // of the length: anything shorter is trembling
inline constexpr double HookAngle = 65;            // degrees: a hook turns at least this sharply
inline constexpr double ClosedGap = 0.15;          // of the length: with a smaller gap the shape is closed
inline constexpr double OverlapTrim = 0.15;        // of the length: longest overshoot removed from a closed shape

// ---- Accepting a shape
inline constexpr double MaxError = 0.08;           // average distance / size
inline constexpr double MarginFactor = 1.15;       // the second best score has to be this much worse ...
inline constexpr double MarginAdd = 0.0008;        // ... plus this
inline constexpr double CornerPenalty = 0.0012;    // added to the score per corner above three
inline constexpr double MaxAreaMismatch = 0.22;    // drawn area against fitted area

inline constexpr double OverlapMean = 0.07;         // of the size: what was cut off lies this near to the shape on average ...
inline constexpr double OverlapMax = 0.15;          // ... and everywhere
inline constexpr double MaxTurning = 1.25;         // way around the middle, counting back and forth / full circle

// Lines
inline constexpr double LineMaxDeviation = 0.055;  // greatest distance / length
inline constexpr double LineMaxDetour = 1.07;      // drawn length / direct distance, without trembling

// Ellipses
inline constexpr double EllipseMaxError = 0.09;    // average distance / shorter radius; keeps narrow rectangles out

// Polygons
inline constexpr double MinCornerTurn = 24;        // degrees: flatter corners are not corners
inline constexpr double MaxCornerTurn = 160;       // degrees: sharper ones are not part of a polygon
inline constexpr double MinSideShare = 0.07;       // of the outline
inline constexpr double MaxSideBend = 0.055;       // average distance of a side from straight / its length

// Arrows
inline constexpr double CornerTolerance = 0.012;   // of the size: line simplification that finds the corners
inline constexpr int ArrowMaxCorners = 26;         // more corners than this is writing
inline constexpr double ShaftMaxDeviation = 0.05;  // greatest distance / length of the shaft
inline constexpr double ShaftMaxDetour = 1.07;
inline constexpr double HeadMinLength = 0.05;      // barb length / shaft length
inline constexpr double HeadMaxLength = 0.62;
inline constexpr double HeadMinAngle = 12;         // degrees between barb and shaft
inline constexpr double HeadMaxAngle = 72;
inline constexpr double HeadMaxAngleDifference = 34;
inline constexpr double HeadMaxLengthRatio = 2.1;  // longer barb / shorter barb
inline constexpr double HeadMaxError = 0.12;       // average distance of the head's points / barb length
inline constexpr double HeadMaxPath = 6.5;         // drawn length of the head / average barb length
inline constexpr qint64 SeparateHeadUs = 1'500'000;  // a separate head has to follow the line within this time ...
inline constexpr qint64 SeparateHeadHoldUs = HoldTimeUs;  // ... not counting the hold that ends the head
inline constexpr double SeparateHeadReach = 0.8;   // distance of its tip from the line's end / barb length

// ---- Tidying up
inline constexpr double SnapDegrees = 4;           // to horizontal or vertical
inline constexpr double EqualSides = 1.12;         // sides or radii with a smaller ratio become equal
inline constexpr double EqualTriangleSides = 1.08; // the same for triangles, where it moves the corners more
inline constexpr double RightAngle = 11;           // degrees a rectangle's corners may differ from 90
inline constexpr double RhombusSides = 1.22;       // greatest ratio of the sides of a diamond
inline constexpr double DiamondUpright = 6;        // degrees: diagonals nearer to the axes make an upright diamond
inline constexpr double RegularSides = 1.28;       // pentagon, hexagon: ratio of sides that still becomes regular
inline constexpr double RegularAngles = 13;        // and the difference of its corners from the regular angle

// ---- Scribble to erase
inline constexpr int ScribbleReversals = 5;        // changes of direction along the main direction
inline constexpr double ScribbleDensity = 4;       // drawn length / diagonal of its area
inline constexpr double ScribbleHysteresis = 0.3;  // of the typical sweep: smaller back-and-forth is trembling
inline constexpr double SweepMin = 0.6;            // a sweep is similar if its length / the median lies between
inline constexpr double SweepMax = 1.6;
inline constexpr double SweepShare = 0.8;          // this share of the sweeps has to be similar
inline constexpr double SweepDetour = 1.045;       // drawn length / direct length of the typical sweep; loops are writing
inline constexpr double ScribbleMinBreadth = 0.1;  // breadth across the sweeps / sweep length; less is underlining
inline constexpr double SweepTremble = 0.1;        // of the typical sweep: finer movements are left out of the drawn length
inline constexpr double SweepSpacing = 0.16;       // breadth per sweep / sweep length; wider is writing
inline constexpr double CoveredShare = 0.6;        // of an older object inside the area
inline constexpr double ShadingEdge = 0.05;        // of the scribble's size: turns this near to a closed outline ...
inline constexpr double ShadingShare = 0.6;        // ... for this share of the turns mean shading, not erasing

}  // namespace wb::tuning
