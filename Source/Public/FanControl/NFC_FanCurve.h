#pragma once

#include <cstdint>
#include <vector>

/** Which of the laptop's two fans something refers to. */
enum class ENFC_FanId : uint8_t {
    Cpu,
    Gpu
};

/** Number of fans on the AN515-57; sizes per-fan arrays. */
constexpr int NFC_FanCount = 2;

/** Built-in curve shapes offered as one-click starting points in the editor. */
enum class ENFC_CurvePreset : uint8_t {
    Silent,
    Balanced,
    Performance
};

/** One editable point of a fan curve. */
struct FNFC_CurvePoint {
    /** Temperature in °C at which this point applies. */
    float TemperatureCelsius = 0.0f;

    /** Fan duty in percent (0-100) wanted at that temperature. */
    float FanPercent = 0.0f;
};

/**
 * Piecewise-linear temperature -> fan duty mapping edited by the user.
 *
 * Between points the duty is interpolated linearly; below the first point the
 * first point's duty applies and above the last point the last point's duty
 * applies, so a curve never leaves the fan undefined.
 *
 * @see FNFC_FanController for hysteresis and ramp limiting applied on top.
 */
struct FNFC_FanCurve {
    /** Points sorted by ascending temperature. Kept between MinPoints and MaxPoints. */
    std::vector<FNFC_CurvePoint> Points;

    /** Fewest points a curve may have (the editor refuses deleting below this). */
    static constexpr size_t MinPoints = 2;

    /** Most points a curve may have (keeps the editor readable). */
    static constexpr size_t MaxPoints = 12;

    /**
     * Fan duty for a temperature.
     * @param TemperatureCelsius Input temperature.
     * @return Duty in percent, 0-100.
     */
    float Evaluate(float TemperatureCelsius) const;

    /**
     * Restores the invariants after editing: sorts by temperature, clamps values
     * to 20-105 °C and 0-100 %, and makes duty non-decreasing with temperature so a
     * hotter chip never gets less airflow.
     */
    void Normalize();

    /**
     * Builds one of the built-in curves.
     * @param Preset Curve shape.
     * @param FanId  Fan the curve is for; the GPU curves start ramping a little earlier.
     * @return The preset curve, already normalized.
     */
    static FNFC_FanCurve MakePreset(ENFC_CurvePreset Preset, ENFC_FanId FanId);
};
