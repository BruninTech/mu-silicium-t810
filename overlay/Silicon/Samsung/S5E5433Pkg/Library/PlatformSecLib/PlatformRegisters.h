#ifndef _PLATFORM_REGISTERS_H_
#define _PLATFORM_REGISTERS_H_

//
// Exynos 5433 Watchdog (watchdog@10020000), CMU_PERIS & PMU WDT controls
//
#define EXYNOS5433_WDT_BASE            0x10020000ULL
#define WDT_WTCON                      0x00
#define WDT_WTCLRINT                   0x0C
#define WDT_WTCON_DISARM_MASK          (BIT5 | BIT2 | BIT0)

#define EXYNOS5433_CMU_PERIS_PCLK_EN   0x10040900ULL
#define CMU_PERIS_PCLK_WDT_APOLLO      BIT17

#define EXYNOS5433_PMU_WDT_DISABLE     0x105C0408ULL
#define EXYNOS5433_PMU_WDT_MASK        0x105C040CULL
#define PMU_WDT_CLUSTER_MASK           (BIT24 | BIT23)

//
// Exynos 5433 Multi-Core Timer (timer@101c0000)
//
#define EXYNOS5433_MCT_BASE          0x101C0000ULL
#define MCT_G_TCON                   0x240
#define MCT_G_WSTAT                  0x24C
#define MCT_G_TCON_START             BIT8
#define MCT_G_WSTAT_TCON             BIT16

//
// Exynos 5433 DECON (decon@13800000)
//
#define DECON_UPDATE                 0x1410
#define DECON_TRIGGER                0x2040
#define DECON_TRIGGER_CMD_START      0xE0000003U

#endif /* _PLATFORM_REGISTERS_H_ */
