#ifndef _PMU_H_
#define _PMU_H_

//
// Exynos 5433 PMU (0x105C0000)
//
#define EXYNOS5433_PMU_BASE         0x105C0000ULL

#define PMU_SWRESET                 0x0400U
#define PMU_INFORM2                 0x0808U
#define PMU_INFORM3                 0x080CU
#define PMU_PS_HOLD_CONTROL         0x330CU

#define SBOOT_NO_LPM_MAGIC          0x12345678U
#define SBOOT_REBOOT_NORMAL         0x12345670U
#define PS_HOLD_OUTPUT_HIGH         BIT8

#endif /* _PMU_H_ */
