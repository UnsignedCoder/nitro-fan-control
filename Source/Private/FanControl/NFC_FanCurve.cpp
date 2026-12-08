#include "Public/FanControl/NFC_FanCurve.h"

#include <algorithm>

float FNFC_FanCurve::Evaluate(float TemperatureCelsius) const {
    if (Points.empty()) {
        // An empty curve can only come from a hand-edited settings file; fail toward cooling.
        return 100.0f;
    }
    if (TemperatureCelsius <= Points.front().TemperatureCelsius) {
        return Points.front().FanPercent;
    }
    if (TemperatureCelsius >= Points.back().TemperatureCelsius) {
        return Points.back().FanPercent;
    }
    for (size_t Index = 1; Index < Points.size(); ++Index) {
        const FNFC_CurvePoint& Upper = Points[Index];
        if (TemperatureCelsius <= Upper.TemperatureCelsius) {
            const FNFC_CurvePoint& Lower = Points[Index - 1];
            const float Span = Upper.TemperatureCelsius - Lower.TemperatureCelsius;
            const float Alpha = Span > 0.0f ? (TemperatureCelsius - Lower.TemperatureCelsius) / Span : 1.0f;
            return Lower.FanPercent + (Upper.FanPercent - Lower.FanPercent) * Alpha;
        }
    }
    return Points.back().FanPercent;
}

void FNFC_FanCurve::Normalize() {
    for (FNFC_CurvePoint& Point : Points) {
        Point.TemperatureCelsius = std::clamp(Point.TemperatureCelsius, 20.0f, 105.0f);
        Point.FanPercent = std::clamp(Point.FanPercent, 0.0f, 100.0f);
    }
    std::stable_sort(Points.begin(), Points.end(), [](const FNFC_CurvePoint& A, const FNFC_CurvePoint& B) {
        return A.TemperatureCelsius < B.TemperatureCelsius;
    });
    for (size_t Index = 1; Index < Points.size(); ++Index) {
        Points[Index].FanPercent = std::max(Points[Index].FanPercent, Points[Index - 1].FanPercent);
    }
    if (Points.size() > MaxPoints) {
        Points.resize(MaxPoints);
    }
}

FNFC_FanCurve FNFC_FanCurve::MakePreset(ENFC_CurvePreset Preset, ENFC_FanId FanId) {
    // The GPU shares heat pipes with the CPU on this chassis but has a lower
    // throttle point, so its curves reach full speed ~4 °C earlier.
    const float GpuShift = FanId == ENFC_FanId::Gpu ? -4.0f : 0.0f;

    FNFC_FanCurve Curve;
    switch (Preset) {
        case ENFC_CurvePreset::Silent:
            Curve.Points = {{50, 0}, {60, 25}, {70, 40}, {80, 60}, {88, 85}, {94, 100}};
            break;
        case ENFC_CurvePreset::Balanced:
            Curve.Points = {{45, 20}, {55, 30}, {65, 45}, {75, 65}, {83, 85}, {90, 100}};
            break;
        case ENFC_CurvePreset::Performance:
            Curve.Points = {{40, 35}, {50, 45}, {60, 60}, {70, 80}, {78, 100}, {90, 100}};
            break;
    }
    for (FNFC_CurvePoint& Point : Curve.Points) {
        Point.TemperatureCelsius += GpuShift;
    }
    Curve.Normalize();
    return Curve;
}
