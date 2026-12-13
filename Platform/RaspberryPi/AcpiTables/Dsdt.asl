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

#if (RPI_MODEL == 4) && RESIDENT_VPU
    // The four cores sit in a processor container so that an idle state of
    // the whole cluster can be described (CLPI below).
    Device (CLU0)
    {
      Name (_HID, "ACPI0010")
      Name (_UID, 0x100)
      Method (_LPI)
      {
        Return (CLPI)
      }
#endif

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
      Method (_LPI)
      {
        Return(PLPI)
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
      Method (_LPI)
      {
        Return(PLPI)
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
      Method (_LPI)
      {
        Return(PLPI)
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
      Method (_LPI)
      {
        Return(PLPI)
      }
      Name (_PSD, Package() { //_PSD: Pstate dependency, all cores, same freq domain
        Package() {5, 0, 0, 0xFD, 4} // 5 entries, Revision 0, Domain 0, HW_ALL, 4 Procs
      })
#endif
    }

#if (RPI_MODEL == 4) && RESIDENT_VPU
    } // CLU0
#endif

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
#if !((RPI_MODEL == 4) && RESIDENT_VPU)
          QWORDMEMORYBUF(02)
          QWORDMEMORYBUF(03)
          // QWORDMEMORYBUF(04)
          // QWORDMEMORYBUF(05)
          QWORDMEMORYBUF(06)
          QWORDMEMORYBUF(07)
          QWORDMEMORYBUF(08)
#endif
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

#if !((RPI_MODEL == 4) && RESIDENT_VPU)
        // GPU
        QWORDMEMORYSET(02, BCM2836_V3D_BUS_OFFSET, BCM2836_V3D_BUS_LENGTH)
        QWORDMEMORYSET(03, BCM2836_HVS_OFFSET, BCM2836_HVS_LENGTH)
        // QWORDMEMORYSET(04, BCM2836_PV0_OFFSET, BCM2836_PV0_LENGTH)
        // QWORDMEMORYSET(05, BCM2836_PV1_OFFSET, BCM2836_PV1_LENGTH)
        QWORDMEMORYSET(06, BCM2836_PV2_OFFSET, BCM2836_PV2_LENGTH)
        QWORDMEMORYSET(07, BCM2836_HDMI0_OFFSET, BCM2836_HDMI0_LENGTH)
        QWORDMEMORYSET(08, BCM2836_HDMI1_OFFSET, BCM2836_HDMI1_LENGTH)
#endif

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
    // V3D is on SCB. Its DMA uses ARM physical addresses, outside GDV0's alias.
    Device (V3D0)
    {
      Name (_HID, "PRP0001")
      Name (_CCA, Zero)
      Name (_DSC, 3) // The static resources are available with V3D off.
      Name (_DSD, Package () {
        ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"), Package () {
          Package () { "compatible", "brcm,2711-v3d" }
        }
      })

      Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, BCM2711_V3D_HUB_BASE, BCM2711_V3D_REG_LENGTH)
        Memory32Fixed (ReadWrite, BCM2711_V3D_CORE0_BASE, BCM2711_V3D_REG_LENGTH)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Shared) { BCM2711_V3D_INTERRUPT }
      })

      RPI_PCC_POWER_RESOURCE (V3PW, RPI_PCC_V3D_ID)
      Name (_PR0, Package () { V3PW })
      Name (_PR3, Package () {})

      Method (_RST, 0, Serialized)
      {
        \_SB.PCOK (\_SB.PCRQ (RPI_PCC_V3D_ID, RPI_PCC_POWER_RESET, Zero))
      }
    }

    Device (VGPU)
    {
      Name (_HID, "LNRO0006")
      Name (_CCA, Zero)
      Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, RPI_VIRTIO_AMP_BASE, RPI_VIRTIO_AMP_BYTES)
        Memory32Fixed (ReadWrite, RPI_VIRTIO_FB_BASE, RPI_VIRTIO_FB_BYTES)
      })
      Name (_DSD, Package () {
        ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"), Package () {
          Package () { "tx-subspace-id", RPI_VIRTIO_PCC_ID },
          Package () { "boot-framebuffer-shared", One }
        }
      })
    }

    // The AML operation region starts after the firmware-owned signature.
#if PCC_LEGACY_LAYOUT
    // Compatibility layout for kernels without the PCC OperationRegion fix.
    OperationRegion (PREG, PCC, RPI_PCC_AML_ID, RPI_PCC_AML_BYTES)
#else
    OperationRegion (PREG, PCC, RPI_PCC_AML_ID, RPI_PCC_AML_BYTES - 4)
#endif
    Field (PREG, DWordAcc, NoLock, Preserve)
    {
#if PCC_LEGACY_LAYOUT
      PSIG, 32,
#endif
      FLAG, 32,
      PLEN, 32,
      COMD, 32,
      PDAT, 32,
      PRSP, 32
    }

    // One request on the AML subspace: Arg0 target, Arg1 command, Arg2 data.
    // Returns Zero on failure, otherwise bit 32 set over the response data
    // word. The response is read here, under the same serialization as the
    // request, so another caller cannot replace it first.
    Method (PCXF, 3, Serialized)
    {
#if PCC_LEGACY_LAYOUT
      Store (ToBuffer (0x50434300 | RPI_PCC_AML_ID), PSIG)
#endif
      Store (ToBuffer (One), FLAG)
      Store (ToBuffer (12), PLEN)
      Store (ToBuffer (Arg2), PDAT)
      Store (ToBuffer ((Arg0 << 8) | Arg1), COMD)
      If (LEqual (PRSP, One)) {
        Return (Or (0x100000000, ToInteger (PDAT)))
      }
      Return (Zero)
    }

    Method (PCRQ, 3, NotSerialized)
    {
      Return (LNotEqual (PCXF (Arg0, Arg1, Arg2), Zero))
    }

    // _ON and _RST have no result value for the OS to check.
    // On rejection, abort AML evaluation with a nonfatal interpreter error
    // so the OS does not commit the transition.
    Method (PCOK, 1, NotSerialized)
    {
      If (LEqual (Arg0, Zero)) {
        Debug = "VPU PCC power request failed"
        Debug = Divide (One, Arg0)
      }
    }

    // Complete _OFF even when the VPU rejects it so OSPM releases its
    // reference and evaluates _ON when the resource is needed again.
    Method (PCOF, 2, NotSerialized)
    {
      If (LEqual (PCRQ (Arg0, RPI_PCC_POWER_OFF, Arg1), Zero)) {
        Debug = "VPU PCC power-off request failed"
      }
    }

    // Device power state as the firmware sees it, for a power resource _STA.
    Method (PCQS, 1, NotSerialized)
    {
      Return (And (PCXF (Arg0, RPI_PCC_POWER_STATE, Zero), One))
    }

    // PCIe: the root complex, the VL805 behind it (USB) and the Ethernet
    // PHY's reset share one gate, so PCI0 or XHC0 and ETH0 all hold it.
    // Platform xHCI needs the firmware to save and restore PCIe headers.
    Method (PCPM, 0, NotSerialized)
    {
      If (CondRefOf (\_SB.SCB0.XHC0)) {
        Return (RPI_PCC_PCIE_PLATFORM_XHCI)
      }
      Return (RPI_PCC_PCIE_ROOT_BRIDGE)
    }

    PowerResource (PCIP, 0, 0)
    {
      Method (_STA, 0, NotSerialized) { Return (PCQS (RPI_PCC_PCIE_ID)) }
      Method (_ON, 0, NotSerialized) { PCOK (PCRQ (RPI_PCC_PCIE_ID, RPI_PCC_POWER_ON, PCPM ())) }
      Method (_OFF, 0, NotSerialized) { PCOF (RPI_PCC_PCIE_ID, PCPM ()) }
    }

    // Hardware error device: the OS reads the HEST error sources when it is
    // notified.
    Device (HED0)
    {
      Name (_HID, EISAID ("PNP0C33"))
      Name (_UID, Zero)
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

      // The VPU counts each kind of event before it rings the doorbell.
      // A count that differs from the one handled last is a new event.
      OperationRegion (GEVT, SystemMemory, RPI_GED_EVENTS, 8)
      Field (GEVT, DWordAcc, NoLock, Preserve) {
        ERRC, 32,   // hardware error records written
        THMC, 32    // temperature changes
      }
      Name (ERRH, Zero)
      Name (THMH, Zero)

      Method (_EVT, 1, Serialized)
      {
        If (LEqual (Arg0, RPI_GED_IRQ)) {
          // Reading the doorbell clears it.
          If (And (GBEL, RPI_GED_PENDING)) {
            Store (ERRC, Local0)
            If (LNotEqual (Local0, ERRH)) {
              Store (Local0, ERRH)
              Notify (HED0, 0x80)
            }
            // The thermal zone is not polled: the OS reads the temperature
            // when it is told that it changed.
            Store (THMC, Local1)
            If (LNotEqual (Local1, THMH)) {
              Store (Local1, THMH)
              Notify (\_SB.EC00.TZ00, 0x80)
            }
          }
        }
      }
    }
#endif

    Device (ETH0)
    {
      Name (_HID, "BCM6E4E")
      Name (_CID, "BCM6E4E")
      Name (_UID, 0x0)
      Name (_CCA, 0x0)
#if (RPI_MODEL == 4) && RESIDENT_VPU
      // The MAC's two clocks. Its registers must not be touched without
      // them. The PHY's power is the OS driver's, over MDIO, but its reset
      // is the PCIe gate.
      RPI_PCC_POWER_RESOURCE (ECLK, RPI_PCC_GENET_ID)
      Name (_PR0, Package () { \_SB.PCIP, ECLK })
      Name (_PR3, Package () {})
#endif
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

        Method (_CRT) { Return (3602) }    // (87C) Critical temp point; the VPU firmware cuts power at 88C
        Method (_HOT) { Return (3592) }    // (86C) HOT state where OS should hibernate; above the VPU firmware's full throttle (85C)
        Method (_PSV) { Return (3532) }    // (80C) Passive cooling (CPU throttling) trip point

        // SSDT inserts _AC0/_AL0 @60C here, if a FAN is configured

#if (RPI_MODEL == 4) && RESIDENT_VPU
        // No _TZP: the VPU raises a Generic Event Device event when the
        // temperature has moved 1 C, and GED0._EVT notifies this zone.
#else
        Name (_TZP, 10)                   //The OSPM must poll this device every 1 seconds
#endif
#if (RPI_MODEL == 4) && RESIDENT_VPU
        Name (_PSL, Package () { \_SB_.CLU0.CPU0, \_SB_.CLU0.CPU1, \_SB_.CLU0.CPU2, \_SB_.CLU0.CPU3 })
#else
        Name (_PSL, Package () { \_SB_.CPU0, \_SB_.CPU1, \_SB_.CPU2, \_SB_.CPU3 })
#endif
      }
    }


#if RESIDENT_VPU
    // Processor idle states: WFI, and a core power-down entered through
    // PSCI CPU_SUSPEND. TF-A saves and restores the core as for a real
    // power-down but nothing removes the core's power yet, so the second
    // state saves nothing today: it is the framework for the VPU to gate
    // the cluster. With every core in WFI the cluster draws 45 mW (600 MHz)
    // to 111 mW (1500 MHz) more than powered off.
    Name (PLPI, Package ()
    {
      0, // Version
      0, // Level index
      2, // Number of states
      Package ()
      {
        1, // Minimum residency, us
        1, // Worst-case wake-up latency, us
        1, // Flags: enabled
        0, // Architectural context lost: none
        0, // Residency counter frequency
        0, // Enabled parent state: none
        // Entry method: the Arm FFH encoding of WFI
        ResourceTemplate () { Register (FFixedHW, 0x20, 0x00, 0x00000000FFFFFFFF, 0x03) },
        ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) }, // Residency counter
        ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) }, // Usage counter
        "WFI",
      },
      Package ()
      {
        100000, // Minimum residency, us: for long sleeps only
        1000,  // Worst-case wake-up latency, us
        1,     // Flags: enabled
        1,     // Architectural context lost: core
        0,     // Residency counter frequency
        1,     // Enabled parent state: the cluster power-down in CLPI
        // Entry method: PSCI CPU_SUSPEND, power_state 0x00010002
        // (power-down type, power level 0, state ID 2)
        ResourceTemplate () { Register (FFixedHW, 0x20, 0x00, 0x0000000000010002, 0x03) },
        ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) }, // Residency counter
        ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) }, // Usage counter
        "core power-down",
      },
    })

    // Idle state of the whole cluster, on the processor container CLU0. A
    // core asks for it together with its own power-down: the entry value
    // here is added to the core state's, giving PSCI power_state 0x01010022
    // (power-down type, power level 1, state ID 0x22), and TF-A grants the
    // cluster part once all four cores have asked. TF-A takes that state as
    // it takes the core power-down, so it saves nothing today. It is where
    // the VPU is to stop the cluster clock, put the SDRAM into self-refresh
    // and stop the PLLs. The residency and latency are placeholders until
    // that sequence exists and has been timed.
    Name (CLPI, Package ()
    {
      0, // Version
      1, // Level index
      1, // Number of states
      Package ()
      {
        1000000, // Minimum residency, us (placeholder)
        50000,   // Worst-case wake-up latency, us (placeholder)
        1,       // Flags: enabled
        1,       // Architectural context lost: core
        0,       // Residency counter frequency
        0,       // Enabled parent state: none
        0x01000020, // Entry method: added to the core state's power_state
        ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) }, // Residency counter
        ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) }, // Usage counter
        "cluster power-down",
      },
    })

    // CPPC frequency requests and counters use the VPU PCC subspace.
    Name(CPCX, Package()
    {
      23, // Number of entries
      03, // Revision
      //
      // Describe processor capabilities (note Register() is 19.6.115)
      //
      2000,  // HighestPerformance - Turbo
      1800,  // Nominal Performance - Maximum Sustained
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
      1500, // Reference performance used by the VPU feedback counters
      600,  // lowest frequency
      1800, // nominal frequency
    })
#endif

#endif

  }
}
