/** @file
 *
 *  Differentiated System Definition Table (DSDT)
 *
 *  Copyright (c) 2020, Pete Batard <pete@akeo.ie>
 *  Copyright (c) 2018-2020, Andrey Warkentin <andrey.warkentin@gmail.com>
 *  Copyright (c) Microsoft Corporation. All rights reserved.
 *  Copyright (c) 2021, ARM Limited. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <IndustryStandard/Bcm2711.h>
#include <IndustryStandard/Bcm2836.h>
#include <IndustryStandard/Bcm2836Gpio.h>
#include <IndustryStandard/Bcm2836Gpu.h>
#include <IndustryStandard/Bcm2836Pwm.h>
#include <IndustryStandard/Bcm2836Sdio.h>
#include <IndustryStandard/Bcm2836SdHost.h>

#include "AcpiTables.h"

//
// The ASL compiler does not support argument arithmetic in functions
// like QWordMemory (). So we need to instantiate dummy qword regions
// that we can then update the Min, Max and Length attributes of.
// The three macros below help accomplish this.
//
// QWORDMEMORYSET specifies a CPU memory range (whose base address is
// BCM2836_SOC_REGISTERS + Offset), and QWORDBUSMEMORYSET specifies
// a VPU memory range (whose base address is provided directly).
//
#define QWORDMEMORYBUF(Index)                                   \
  QWordMemory (ResourceProducer,,                               \
    MinFixed, MaxFixed, NonCacheable, ReadWrite,                \
    0x0, 0x0, 0x0, 0x0, 0x1,,, RB ## Index)

#define QWORDMEMORYSET(Index, Offset, Length)                   \
  CreateQwordField (RBUF, RB ## Index._MIN, MI ## Index)        \
  CreateQwordField (RBUF, RB ## Index._MAX, MA ## Index)        \
  CreateQwordField (RBUF, RB ## Index._LEN, LE ## Index)        \
  Store (Length, LE ## Index)                                   \
  Add (BCM2836_SOC_REGISTERS, Offset, MI ## Index)              \
  Add (MI ## Index, LE ## Index - 1, MA ## Index)

#define QWORDBUSMEMORYSET(Index, Base, Length)                  \
  CreateQwordField (RBUF, RB ## Index._MIN, MI ## Index)        \
  CreateQwordField (RBUF, RB ## Index._MAX, MA ## Index)        \
  CreateQwordField (RBUF, RB ## Index._LEN, LE ## Index)        \
  Store (Base, MI ## Index)                                     \
  Store (Length, LE ## Index)                                   \
  Add (MI ## Index, LE ## Index - 1, MA ## Index)


// ACPI OSC for Platform-Wide Capability
#define OSC_CAP_PRAGG_SUPPORT         (1U)
#define OSC_CAP_OST_SUPPORT           (1U << 1)
#define OSC_CAP_PR3_SUPPORT           (1U << 2)
#define OSC_CAP_EJECT_SUPPORT         (1U << 3)
#define OSC_CAP_APEI_SUPPORT          (1U << 4)
#define OSC_CAP_CPPC_SUPPORT          (1U << 5)
#define OSC_CAP_CPPC2_SUPPORT         (1U << 6)
#define OSC_CAP_PLAT_COORDINATED_LPI  (1U << 7)
#define OSC_CAP_OS_INITIATED_LPI      (1U << 8)
#define OSC_CAP_TFP_SUPPORT           (1U << 9)
#define OSC_CAP_16PSTATE_SUPPORT      (1U << 10)
#define OSC_CAP_GED_SUPPORT           (1U << 11)
#define OSC_CAP_CPPC_HIGH_SUPPORT     (1U << 12)
#define OSC_CAP_IRS_SUPPORT           (1U << 13)
#define OSC_CAP_FLEX_CPPC_SUPPORT     (1U << 14)
#define OSC_CAP_GHES_SUPPORT          (1U << 15)
#define OSC_CAP_CPPC_MULT_SUPPORT     (1U << 16)
#define OSC_CAP_SRAT_INIT_SUPPORT     (1U << 17)
#define OSC_CAP_USB4_SUPPORT          (1U << 18)
#define OSC_CAP_TRUEBAT_SUPPORT       (1U << 19)
#define OSC_CAP_PCI_GAS_SUPPORT       (1U << 20)


DefinitionBlock ("Dsdt.aml", "DSDT", 2, "RPIFDN", "RPI", 2)
{
  Scope (\_SB_)
  {
    include ("Pep.asl")

    Method (_OSC, 4, Serialized)  { // _OSC: Operating System Capabilities
      CreateDWordField (Arg3, 0x00, STS0)
      CreateDWordField (Arg3, 0x04, CAP0)
      Name (OSCS, 0x1)
      STS0 &= ~0x1F

      If ((Arg0 == ToUUID ("0811b06e-4a27-44f9-8d60-3cbbc22e7b48"))) { /*  Platform-wide Capabilities */
#if (RPI_MODEL == 4)
        If (!(Arg1 == One)) {
          STS0 |= 0x0A    /* Unable to process request + Unkown Revision */
        } Else {
          /* this is bonkers wrong because we are clearing support for these  values */
          /* CAP0 &= ~0x4020  CPPC support + Flexable Address Space for CPPC */

	  /* should really clear everything we don't support but... new ones */
	  /* so we should mask everything we don't explicity support get added*/    
	  OSCS = CAP0;
/*	  CAP0 &= (OSC_CAP_CPPC_SUPPORT|OSC_CAP_CPPC2_SUPPORT|OSC_CAP_OS_INITIATED_LPI|OSC_CAP_FLEX_CPPC_SUPPORT)*/
	  If (OSCS != CAP0) {
             STS0 |= 0x10    /* capabilities masked */
	  }
        }
#else
        CAP0 = 0        /* Nothing supported */
        STS0 |= 0x10    /* capabilities masked */
#endif
      } ElseIf ((Arg0 == ToUUID ("33DB4D5B-1FF7-401C-9657-7441C03DD766"))) {
        /* PCI Capabilities */
        STS0 |= 0x02 /* Unable to process request */
      } Else {
        STS0 |= 0x06 /* Unable to process request + Unrecognized UUID */
      }
      Return (Arg3)
    }

    Device (CPU0)
    {
      Name (_HID, "ACPI0007")
      Name (_UID, 0x0)
      Method (_STA)
      {
        Return (0xf)
      }
#if (RPI_MODEL == 4) && RESIDENT_VPU
      Method (_CPC)
      {
        Return(CPCX)
      }
      Name (_PSD, Package() {  //_PSD: Pstate dependency, all cores, same freq domain
        Package() {5, 0, 0, 0xFD, 4} // 5 entries, Revision 0, Domain 0, HW_ALL, 4 Procs
      })
#endif
    }
    Device (CPU1)
    {
      Name (_HID, "ACPI0007")
      Name (_UID, 0x1)
      Method (_STA)
      {
        Return (0xf)
      }
#if (RPI_MODEL == 4) && RESIDENT_VPU
      Method (_CPC)
      {
        Return(CPCX)
      }
      Name (_PSD, Package() { //_PSD: Pstate dependency, all cores, same freq domain
        Package() {5, 0, 0, 0xFD, 4} // 5 entries, Revision 0, Domain 0, HW_ALL, 4 Procs
      })
#endif
    }

    Device (CPU2)
    {
      Name (_HID, "ACPI0007")
      Name (_UID, 0x2)
      Method (_STA)
      {
        Return (0xf)
      }
#if (RPI_MODEL == 4) && RESIDENT_VPU
      Method (_CPC)
      {
        Return(CPCX)
      }
      Name (_PSD, Package() { //_PSD: Pstate dependency, all cores, same freq domain
        Package() {5, 0, 0, 0xFD, 4} // 5 entries, Revision 0, Domain 0, HW_ALL, 4 Procs
      })
#endif
    }

    Device (CPU3)
    {
      Name (_HID, "ACPI0007")
      Name (_UID, 0x3)
      Method (_STA)
      {
        Return (0xf)
      }
#if (RPI_MODEL == 4) && RESIDENT_VPU
      Method (_CPC)
      {
        Return(CPCX)
      }
      Name (_PSD, Package() { //_PSD: Pstate dependency, all cores, same freq domain
        Package() {5, 0, 0, 0xFD, 4} // 5 entries, Revision 0, Domain 0, HW_ALL, 4 Procs
      })
#endif
    }

    //
    // GPU device container describes the DMA translation required
    // when a device behind the GPU wants to access Arm memory.
    // Only the first GB can be addressed.
    //
    Device (GDV0)
    {
      Name (_HID, "ACPI0004")
      Name (_UID, 0x1)
      Name (_CCA, 0x0)

      Method (_CRS, 0, Serialized) {
        //
        // Container devices with _DMA must have _CRS, meaning GDV0
        // to provide all resources that GpuDevs.asl consume (except
        // interrupts).
        //
        Name (RBUF, ResourceTemplate () {
          QWORDMEMORYBUF(01)
          QWORDMEMORYBUF(02)
          QWORDMEMORYBUF(03)
          // QWORDMEMORYBUF(04)
          // QWORDMEMORYBUF(05)
          QWORDMEMORYBUF(06)
          QWORDMEMORYBUF(07)
          QWORDMEMORYBUF(08)
          QWORDMEMORYBUF(09)
          QWORDMEMORYBUF(10)
          QWORDMEMORYBUF(11)
          QWORDMEMORYBUF(12)
          QWORDMEMORYBUF(13)
          QWORDMEMORYBUF(14)
          QWORDMEMORYBUF(15)
          // QWORDMEMORYBUF(16)
          QWORDMEMORYBUF(17)
          QWORDMEMORYBUF(18)
          QWORDMEMORYBUF(19)
          QWORDMEMORYBUF(20)
          QWORDMEMORYBUF(21)
          QWORDMEMORYBUF(22)
          QWORDMEMORYBUF(23)
          QWORDMEMORYBUF(24)
          QWORDMEMORYBUF(25)
        })

        // USB
        QWORDMEMORYSET(01, BCM2836_USB_OFFSET, BCM2836_USB_LENGTH)

        // GPU
        QWORDMEMORYSET(02, BCM2836_V3D_BUS_OFFSET, BCM2836_V3D_BUS_LENGTH)
        QWORDMEMORYSET(03, BCM2836_HVS_OFFSET, BCM2836_HVS_LENGTH)
        // QWORDMEMORYSET(04, BCM2836_PV0_OFFSET, BCM2836_PV0_LENGTH)
        // QWORDMEMORYSET(05, BCM2836_PV1_OFFSET, BCM2836_PV1_LENGTH)
        QWORDMEMORYSET(06, BCM2836_PV2_OFFSET, BCM2836_PV2_LENGTH)
        QWORDMEMORYSET(07, BCM2836_HDMI0_OFFSET, BCM2836_HDMI0_LENGTH)
        QWORDMEMORYSET(08, BCM2836_HDMI1_OFFSET, BCM2836_HDMI1_LENGTH)

        // Mailbox
        QWORDMEMORYSET(09, BCM2836_MBOX_OFFSET, BCM2836_MBOX_LENGTH)

        // VCHIQ
        QWORDMEMORYSET(10, BCM2836_VCHIQ_OFFSET, BCM2836_VCHIQ_LENGTH)

        // GPIO
        QWORDMEMORYSET(11, GPIO_OFFSET, GPIO_LENGTH)

        // I2C
        QWORDMEMORYSET(12, BCM2836_I2C1_OFFSET, BCM2836_I2C1_LENGTH)
        QWORDMEMORYSET(13, BCM2836_I2C2_OFFSET, BCM2836_I2C2_LENGTH)

        // SPI
        QWORDMEMORYSET(14, BCM2836_SPI0_OFFSET, BCM2836_SPI0_LENGTH)
        QWORDMEMORYSET(15, BCM2836_SPI1_OFFSET, BCM2836_SPI1_LENGTH)
        // QWORDMEMORYSET(16, BCM2836_SPI2_OFFSET, BCM2836_SPI2_LENGTH)

        // PWM
        QWORDMEMORYSET(17, BCM2836_PWM_DMA_OFFSET, BCM2836_PWM_DMA_LENGTH)
        QWORDMEMORYSET(18, BCM2836_PWM_CTRL_OFFSET, BCM2836_PWM_CTRL_LENGTH)
        QWORDBUSMEMORYSET(19, BCM2836_PWM_BUS_BASE_ADDRESS, BCM2836_PWM_BUS_LENGTH)
        QWORDBUSMEMORYSET(20, BCM2836_PWM_CTRL_UNCACHED_BASE_ADDRESS, BCM2836_PWM_CTRL_UNCACHED_LENGTH)
        QWORDMEMORYSET(21, BCM2836_PWM_CLK_OFFSET, BCM2836_PWM_CLK_LENGTH)

        // UART
        QWORDMEMORYSET(22, BCM2836_PL011_UART_OFFSET, BCM2836_PL011_UART_LENGTH)
        QWORDMEMORYSET(23, BCM2836_MINI_UART_OFFSET, BCM2836_MINI_UART_LENGTH)

        // SDC
        QWORDMEMORYSET(24, MMCHS1_OFFSET, MMCHS1_LENGTH)
        QWORDMEMORYSET(25, SDHOST_OFFSET, SDHOST_LENGTH)

        Return (RBUF)
      }

      Name (_DMA, ResourceTemplate() {
        //
        // Only the first GB is available.
        // Bus 0xC0000000 -> CPU 0x00000000.
        //
        QWordMemory (ResourceProducer,
          ,
          MinFixed,
          MaxFixed,
          NonCacheable,
          ReadWrite,
          0x0,
          0x00000000C0000000, // MIN
          0x00000000FFFFFFFF, // MAX
          0xFFFFFFFF40000000, // TRA
          0x0000000040000000, // LEN
          ,
          ,
          )
      })
      include ("GpuDevs.asl")
    }

#if (RPI_MODEL == 4)
#if RESIDENT_VPU
#if PCC_NATIVE_TEST
    // The AML operation region starts after the firmware-owned signature.
#if PCC_FEDORA_TEST_LAYOUT
    // Diagnostic layout for Fedora 7.2.11's pre-fix interpreter and handler.
    OperationRegion (PREG, PCC, RPI_PCC_AML_ID, RPI_PCC_AML_BYTES)
#else
    OperationRegion (PREG, PCC, RPI_PCC_AML_ID, RPI_PCC_AML_BYTES - 4)
#endif
    Field (PREG, DWordAcc, NoLock, Preserve)
    {
#if PCC_FEDORA_TEST_LAYOUT
      PSIG, 32,
#endif
      FLAG, 32,
      PLEN, 32,
      COMD, 32,
      PDAT, 32,
      PRSP, 32
    }

    Method (PCRQ, 3, Serialized)
    {
#if PCC_FEDORA_TEST_LAYOUT
      Store (ToBuffer (0x50434300 | RPI_PCC_AML_ID), PSIG)
#endif
      Store (ToBuffer (One), FLAG)
      Store (ToBuffer (12), PLEN)
      Store (ToBuffer (Arg2), PDAT)
      Store (ToBuffer ((Arg0 << 8) | Arg1), COMD)
      Return (LEqual (PRSP, One))
    }

    Device (GED0)
    {
      Name (_HID, "ACPI0013")
      Name (_UID, Zero)
      Name (_CRS, ResourceTemplate () {
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { RPI_GED_IRQ }
      })
      OperationRegion (GDBL, SystemMemory, RPI_GED_DOORBELL, 4)
      Field (GDBL, DWordAcc, NoLock, Preserve) { GBEL, 32 }

      Method (_EVT, 1, Serialized)
      {
        If (LEqual (Arg0, RPI_GED_IRQ)) {
          If (And (GBEL, RPI_GED_PENDING)) {
            Notify (GED0, 0x80)
          }
        }
      }
    }
#else
    OperationRegion (PDBL, SystemMemory, RPI_PCC_DOORBELL, 4)
    Field (PDBL, DWordAcc, NoLock, Preserve) { DBEL, 32 }

    // Submit a firmware command for an AML-owned PCC subspace.
    Method (PCRQ, 3, Serialized)
    {
      If (LOr (LLess (Arg0, RPI_PCC_FAN_ID), LGreater (Arg0, RPI_PCC_WLAN_ID))) {
        Return (Zero)
      }
      Store (RPI_PCC_CPPC_BASE + Arg0 * RPI_PCC_STRIDE, Local0)
      OperationRegion (PCSH, SystemMemory, Local0, RPI_PCC_BYTES)
      Field (PCSH, WordAcc, NoLock, Preserve) {
        PSIG, 32,
        PCMD, 16,
        PSTS, 16,
        PDAT, 32
      }

      If (LOr (LNotEqual (PSIG, 0x50434300 | Arg0), LNot (And (PSTS, One)))) {
        Return (Zero)
      }
      Store (Arg2, PDAT)
      Store (Arg1, PCMD)
      Store (Zero, PSTS)
      Store (One, DBEL)
      Store (100, Local1)
      While (LAnd (Local1, LNot (And (PSTS, One)))) {
        Sleep (10)
        Decrement (Local1)
      }
      Return (LEqual (And (PSTS, 0x5), One))
    }
#endif
#endif

    Device (ETH0)
    {
      Name (_HID, "BCM6E4E")
      Name (_CID, "BCM6E4E")
      Name (_UID, 0x0)
      Name (_CCA, 0x0)
      Method (_STA)
      {
        Return (0xf)
      }
      Method (_CRS, 0x0, Serialized)
      {
        Name (RBUF, ResourceTemplate ()
        {
          // No need for MEMORY32SETBASE on Genet as we have a straight base address constant
          MEMORY32FIXED (ReadWrite, GENET_BASE_ADDRESS, GENET_LENGTH, )
          Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { GENET_INTERRUPT0, GENET_INTERRUPT1 }
        })
        Return (RBUF)
      }
      Name (_DSD, Package () {
        ToUUID("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
          Package () { "brcm,max-dma-burst-size", 0x08 },
          Package () { "phy-mode", "rgmii-rxid" },
        }
      })
    }

    // Define a simple thermal zone. The idea here is we compute the SOC temp
    // via a register we can read, and give it to the OS. This enables basic
    // reports from the "sensors" utility, and the OS can then poll and take
    // actions if that temp exceeds any of the given thresholds.
    Device (EC00)
    {
      Name (_HID, EISAID ("PNP0C06"))
      Name (_CCA, 0x0)

      // all temps in are tenths of K (aka 2732 is the min temps in Linux (aka 0C))
      ThermalZone (TZ00) {
        Method (_TMP, 0, Serialized) {
          OperationRegion (TEMS, SystemMemory, THERM_SENSOR, 0x8)
          Field (TEMS, DWordAcc, NoLock, Preserve) {
            TMPS, 32
          }
          return (((410040 - ((TMPS & 0x3ff) * 487)) / 100) + 2732);
        }
        Method (_SCP, 3) { }               // receive cooling policy from OS

        Method (_CRT) { Return (3632) }    // (90C) Critical temp point (immediate power-off)
        Method (_HOT) { Return (3582) }    // (85C) HOT state where OS should hibernate
        Method (_PSV) { Return (3532) }    // (80C) Passive cooling (CPU throttling) trip point

        // SSDT inserts _AC0/_AL0 @60C here, if a FAN is configured

        Name (_TZP, 10)                   //The OSPM must poll this device every 1 seconds
        Name (_PSL, Package () { \_SB_.CPU0, \_SB_.CPU1, \_SB_.CPU2, \_SB_.CPU3 })
      }
    }


#if RESIDENT_VPU
    // CPPC frequency requests and counters use the VPU PCC subspace.
    Name(CPCX, Package()
    {
      23, // Number of entries
      03, // Revision
      //
      // Describe processor capabilities (note Register() is 19.6.115)
      //
      1700,  // HighestPerformance - Turbo
      1500,  // Nominal Performance - Maximum Sustained
      600,   // Lowest nonlinear Performance
      600,   // LowestPerformance
      ResourceTemplate() {Register(SystemMemory,  0, 0,          0, 0)}, // Guaranteed Performance (optional)
      ResourceTemplate() {Register(PCC,          32, 0,        0x8, 0)}, // Desired Performance register
      ResourceTemplate() {Register(SystemMemory,  0, 0,          0, 0)}, // Minimum PerformanceRegister (optional)
      ResourceTemplate() {Register(SystemMemory,  0, 0,          0, 0)}, // Maximum PerformanceRegister (optional)
      ResourceTemplate() {Register(SystemMemory,  0, 0,          0, 0)}, // Perf ReductionToleranceRegister (optional)
      ResourceTemplate() {Register(SystemMemory,  0, 0,          0, 0)}, // Time window  register (optional)
      ResourceTemplate() {Register(SystemMemory,  0, 0,          0, 0)}, // Counter wrap around time (optional)
      ResourceTemplate() {Register(PCC,          32, 0,        0x0, 0)}, // Reference counter register (PPERF)
      ResourceTemplate() {Register(PCC,          32, 0,        0x4, 0)}, // Delivered counter register (APERF)
      ResourceTemplate() {Register(SystemMemory,  0, 0,          0, 0)}, // Performance limited register (optional)
      ResourceTemplate() {Register(SystemMemory,  0, 0,          0, 0)}, // Enable register (optional)
      0, // Autonomous  selection enable register (optional)
      ResourceTemplate() {Register(SystemMemory,  0, 0, 0, 0)}, // Autonomous activity window register (optional)
      ResourceTemplate() {Register(SystemMemory,  0, 0, 0, 0)}, // Autonomous energy performance preference register (optional)
      0,    // Reference performance
      600,  // lowest frequency
      1500, // nominal frequency
    })
#endif

#endif

  }
}
