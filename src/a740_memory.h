#pragma once
/* Firmware-selected LPDDR plan entry, not a live measurement.
 * Estimate peak bandwidth using two transfers per WCK and a 64-bit bus. */
#define A740_DDR_CLOCK_HZ (4224ULL * 1000000ULL)
/* Display the fixed effective transfer rate through WDDM frequency fields. */
#define A740_DDR_MAX_HZ (A740_DDR_CLOCK_HZ * 2ULL)
/* Fixed WDDM display value. The OC field stays zero. */
#define A740_DDR_REPORTED_HZ A740_DDR_MAX_HZ
#define A740_DDR_PEAK_BYTES_PER_SEC (A740_DDR_MAX_HZ * (64ULL / 8ULL))
