#ifndef METER_CONFIG_H
#define METER_CONFIG_H

// ---------------------------------------------------------------------------
// Compile-time meter-type selection. Exactly one of METER_ELECTRICITY /
// METER_WATER / METER_GAS is active. Default = electricity so the diagnostic
// builds under src/diag/ (which do NOT include this header) and any bare build
// keep the original behaviour.
// ---------------------------------------------------------------------------
#if (defined(METER_ELECTRICITY) + defined(METER_WATER) + defined(METER_GAS)) > 1
#error "Define exactly one of METER_ELECTRICITY, METER_WATER, METER_GAS"
#elif !defined(METER_ELECTRICITY) && !defined(METER_WATER) && !defined(METER_GAS)
#define METER_ELECTRICITY
#endif

// ------------------------------ Common BTHome ------------------------------
#define BTHOME_UUID_LSB   0xD2     // service UUID 0xFCD2, little-endian
#define BTHOME_UUID_MSB   0xFC
#define BTHOME_DEVINFO    0x40     // BTHome v2, unencrypted
#define BTHOME_ID_BATTERY 0x01     // uint8, %

#if defined(METER_ELECTRICITY)
  #define DEVICE_NAME           "NiK-2104"
  // quantity: energy 0x4D uint32, x0.001 kWh (Wh). Accumulate in uWh.
  #define QTY_OBJ_ID            0x4D
  #define QTY_OBJ_BYTES         4
  #define QTY_ACCUM_PER_PULSE   156250ULL      // uWh / pulse (0.15625 Wh @ 6400 imp/kWh)
  #define QTY_ACCUM_PER_RAW     1000000ULL     // uWh per reported raw unit (Wh)
  #define QTY_SAVE_ACCUM        1000000000ULL  // persist each +1 kWh
  // rate: power 0x0B uint24, x0.01 W
  #define RATE_OBJ_ID           0x0B
  #define RATE_OBJ_BYTES        3
  #define RATE_CONST            56250000UL     // 100 * 562500  -> x0.01 W
  #define RATE_MAX              16777215UL     // uint24 max
  #define PULSES_PER_BLE_SEND   50
  // sensor: optical phototransistor on AIN0 (P0.02); flash pulls HIGH -> detect UP
  #define PULSE_AIN             LPCOMP_PSEL_PSEL_AnalogInput0
  #define PULSE_ANADETECT       LPCOMP_ANADETECT_ANADETECT_Up
  #ifndef LPCOMP_REF_DIV
  #define LPCOMP_REF_DIV        LPCOMP_REFSEL_REFSEL_Ref7_8Vdd
  #endif
  // (no pin pull-up; EXT_VCC stays ON for the sensor)
  #ifndef BATT_MV_FULL
  #define BATT_MV_FULL          4200
  #endif
  #ifndef BATT_MV_EMPTY
  #define BATT_MV_EMPTY         3000
  #endif

#elif defined(METER_WATER)
  #define DEVICE_NAME           "Apator-JS90"
  // quantity: water 0x4F uint32, x0.001 L (mL). Accumulate in mL.
  #define QTY_OBJ_ID            0x4F
  #define QTY_OBJ_BYTES         4
  #define QTY_ACCUM_PER_PULSE   10000ULL       // mL / pulse (10 L)
  #define QTY_ACCUM_PER_RAW     1ULL           // accum already in object raw (mL)
  #define QTY_SAVE_ACCUM        100000ULL      // persist each +100 L
  // rate: volume flow rate 0x49 uint16, x0.001 m3/hr
  #define RATE_OBJ_ID           0x49
  #define RATE_OBJ_BYTES        2
  #define RATE_CONST            36000000UL     // 10 L/pulse -> m3/hr raw (x0.001)
  #define RATE_MAX              65535UL        // uint16 max
  #define PULSES_PER_BLE_SEND   1
  // sensor: reed on AIN5 (A1 / P0.29), pull-up, closes to GND -> detect DOWN @ VDD/2
  #define PULSE_AIN             LPCOMP_PSEL_PSEL_AnalogInput5
  #define PULSE_ANADETECT       LPCOMP_ANADETECT_ANADETECT_Down
  #ifndef LPCOMP_REF_DIV
  #define LPCOMP_REF_DIV        LPCOMP_REFSEL_REFSEL_Ref4_8Vdd
  #endif
  #define PULSE_PULLUP_PSEL     29             // P0.29 absolute pin number
  #define PULSE_DISABLE_EXTVCC  1
  #ifndef BATT_MV_FULL
  #define BATT_MV_FULL          3000           // CR2032
  #endif
  #ifndef BATT_MV_EMPTY
  #define BATT_MV_EMPTY         2000
  #endif

#elif defined(METER_GAS)
  #define DEVICE_NAME           "SAMGAS-2001"
  // quantity: gas 0x4C uint32, x0.001 m3. Accumulate in 0.001 m3 units.
  #define QTY_OBJ_ID            0x4C
  #define QTY_OBJ_BYTES         4
  #define QTY_ACCUM_PER_PULSE   10ULL          // 0.001 m3 units / pulse (0.01 m3 = 10x)
  #define QTY_ACCUM_PER_RAW     1ULL
  #define QTY_SAVE_ACCUM        1000ULL        // persist each +1 m3
  // rate: volume flow rate 0x49 uint16, x0.001 m3/hr
  #define RATE_OBJ_ID           0x49
  #define RATE_OBJ_BYTES        2
  #define RATE_CONST            36000000UL     // 10 L/pulse (= 0.01 m3) -> same as water
  #define RATE_MAX              65535UL
  #define PULSES_PER_BLE_SEND   1
  #define PULSE_AIN             LPCOMP_PSEL_PSEL_AnalogInput5
  #define PULSE_ANADETECT       LPCOMP_ANADETECT_ANADETECT_Down
  #ifndef LPCOMP_REF_DIV
  #define LPCOMP_REF_DIV        LPCOMP_REFSEL_REFSEL_Ref4_8Vdd
  #endif
  #define PULSE_PULLUP_PSEL     29
  #define PULSE_DISABLE_EXTVCC  1
  #ifndef BATT_MV_FULL
  #define BATT_MV_FULL          3000
  #endif
  #ifndef BATT_MV_EMPTY
  #define BATT_MV_EMPTY         2000
  #endif
#endif

#endif // METER_CONFIG_H
