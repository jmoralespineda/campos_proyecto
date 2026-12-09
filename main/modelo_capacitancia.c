#include "modelo_capacitancia.h"

#include <math.h>

/* Modelo IDEAL de astable 555: no incluye fugas, retardos ni C parasita. */
static const double LN_2 = 0.69314718055994530942;

static double resistencia_temporizacion_ohm(void)
{
    return RA_NOMINAL_OHM + 2.0 * RB_NOMINAL_OHM;
}

double cafe_frecuencia_hz(uint32_t pulsos, int64_t tiempo_us)
{
    if (tiempo_us <= 0) {
        return NAN;
    }
    return (double)pulsos * 1000000.0 / (double)tiempo_us;
}

double cafe_capacitancia_equivalente_pf(double frecuencia_hz)
{
    if (!isfinite(frecuencia_hz) || frecuencia_hz <= 0.0) {
        return NAN;
    }
    return 1.0e12 / (LN_2 * resistencia_temporizacion_ohm() * frecuencia_hz);
}

double cafe_frecuencia_ideal_hz(double capacitancia_pf)
{
    if (!isfinite(capacitancia_pf) || capacitancia_pf <= 0.0) {
        return NAN;
    }
    return 1.0e12 / (LN_2 * resistencia_temporizacion_ohm() * capacitancia_pf);
}

double cafe_delta_capacitancia_pf(double frecuencia_vacia_hz,
                                  double frecuencia_muestra_hz)
{
    double cv = cafe_capacitancia_equivalente_pf(frecuencia_vacia_hz);
    double cm = cafe_capacitancia_equivalente_pf(frecuencia_muestra_hz);
    if (!isfinite(cv) || !isfinite(cm)) {
        return NAN;
    }
    return cm - cv;
}
