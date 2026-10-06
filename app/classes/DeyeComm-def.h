#ifndef DEYECOMM_DEFINITION_H
#define DEYECOMM_DEFINITION_H

#include "SofarComm-def.h"

/*
 * Deye / Sunsynk single-phase hybrid (LP family): holding registers, FC03.
 * Register numbers match common public maps (e.g. Sunsynk/Deye Modbus docs).
 * Sign of grid_power is firmware-dependent; use grid_power_invert in config.ini if needed.
 */
#define DEYE_REG_RUNSTATE 586
#define DEYE_REG_GRID_V 587
#define DEYE_REG_GRID_I 588
#define DEYE_REG_GRID_HZ 609
#define DEYE_REG_GRID_P 610
#define DEYE_REG_BATT_P 590
#define DEYE_REG_BATT_V 631
#define DEYE_REG_BATT_I 632
#define DEYE_REG_BATT_SOC 633
#define DEYE_REG_BATT_SOH 184
#define DEYE_REG_BATT_TEMP 712
#define DEYE_REG_BATT_CYCLES 115
#define DEYE_REG_PV1 672
#define DEYE_REG_PV2 673

// Register table (deye_mqtt_status_reads) is file-local in DeyeComm-rtos.cpp

#endif
