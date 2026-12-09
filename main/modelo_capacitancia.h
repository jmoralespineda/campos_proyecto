#ifndef MODELO_CAPACITANCIA_H
#define MODELO_CAPACITANCIA_H

#include <stdint.h>

/* Parámetros nominales del oscilador LMC555 (no son valores medidos). */
#define RA_NOMINAL_OHM 200000.0
#define RB_NOMINAL_OHM 300000.0

/* Todas las funciones son independientes de ESP-IDF y del hardware. */
double cafe_frecuencia_hz(uint32_t pulsos, int64_t tiempo_us);
double cafe_capacitancia_equivalente_pf(double frecuencia_hz);
double cafe_frecuencia_ideal_hz(double capacitancia_pf);
double cafe_delta_capacitancia_pf(double frecuencia_vacia_hz,
                                  double frecuencia_muestra_hz);

#endif
