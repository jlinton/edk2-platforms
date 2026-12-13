/** @file
 *
 *  [DSDT] Serial devices (UART).
 *
 *  Copyright (c) 2021, ARM Limited. All rights reserved.
 *  Copyright (c) 2020, Pete Batard <pete@akeo.ie>
 *  Copyright (c) 2018, Andrey Warkentin <andrey.warkentin@gmail.com>
 *  Copyright (c) Microsoft Corporation. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <IndustryStandard/Bcm2836.h>

#include "AcpiTables.h"

#if (RPI_MODEL == 4) && RESIDENT_VPU
#define BTH_UART_LINES 0xC0  // RTS and CTS
#define BTH_UART_FLOW FlowControlHardware
#else
#define BTH_UART_LINES 0x00
#define BTH_UART_FLOW FlowControlNone
#endif

// PL011 based UART.
Device (URT0)
{
  Name (_HID, "BCM2837")
  Name (_CID, "ARMH0011")
  Name (_UID, 0x4)
  Name (_CCA, 0x0)
  Method (_STA)
  {
    Return (0xf)
  }
  Name (RBUF, ResourceTemplate ()
  {
    MEMORY32FIXED (ReadWrite, 0, BCM2836_PL011_UART_LENGTH, RMEM)
    Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { BCM2836_PL011_UART_INTERRUPT }
  })
  Method (_CRS, 0x0, Serialized)
  {
    MEMORY32SETBASE (RBUF, RMEM, RBAS, BCM2836_PL011_UART_OFFSET)
    Return (^RBUF)
  }

  Name (CLCK, 48000000)

  Name (_DSD, Package ()
  {
    ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"), Package ()
    {
      Package (2) { "clock-frequency", CLCK },
    }
  })
}

//
// UART Mini.
//
// This device is referenced in the DBG2 table, which will cause the system to
// not start the driver when the debugger is enabled and to mark the device
// with problem code 53 (CM_PROB_USED_BY_DEBUGGER).
//

Device (URTM)
{
  Name (_HID, "BCM2836")
  Name (_CID, "BCM2836")
  Name (_UID, 0x0)
  Name (_CCA, 0x0)
#if (RPI_MODEL == 4) && RESIDENT_VPU
  // ACPI supplies the input frequency. The UART needs its AUX gate too.
  OperationRegion (AUXE, SystemMemory, BCM2836_SOC_REGISTERS + BCM2836_AUX_ENABLES_OFFSET, 4)
  Field (AUXE, DWordAcc, NoLock, Preserve) { MUEN, 1 }

  PowerResource (MUPW, 0, 0)
  {
    Method (_STA, 0, NotSerialized) { Return (MUEN) }
    Method (_ON, 0, Serialized) { Store (One, MUEN) }
    Method (_OFF, 0, Serialized) { Store (Zero, MUEN) }
  }

  Name (_PR0, Package () { MUPW })
  Name (_PR3, Package () {})

  OperationRegion (MUSR, SystemMemory,
    BCM2836_MINI_UART_BASE_ADDRESS + BCM2836_MINI_UART_MSR_OFFSET, 4)
  Field (MUSR, DWordAcc, NoLock, Preserve) { , 4, CTSA, 1 }

  OperationRegion (MUCT, SystemMemory,
    BCM2836_MINI_UART_BASE_ADDRESS + BCM2836_MINI_UART_CNTL_OFFSET, 4)
  Field (MUCT, DWordAcc, NoLock, Preserve)
  {
        , 2,
    ARTS, 1, // Automatic RTS from receive FIFO level
        , 3,
    RPOL, 1  // Active-low automatic RTS
  }

  Method (BRTS, 1, Serialized)
  {
    If (Arg0) {
      Store (One, RPOL)
      Store (One, ARTS)
    } Else {
      Store (Zero, ARTS)
      Store (Zero, RPOL)
    }
  }
#endif
  Method (_STA)
  {
    Return (0xf)
  }
  Name (RBUF, ResourceTemplate ()
  {
    MEMORY32FIXED (ReadWrite, 0, BCM2836_MINI_UART_LENGTH, RMEM)
    Interrupt(ResourceConsumer, Level, ActiveHigh, Shared) { BCM2836_MINI_UART_INTERRUPT }

  })
  Method (_CRS, 0x0, Serialized)
  {
    MEMORY32SETBASE (RBUF, RMEM, RBAS, BCM2836_MINI_UART_OFFSET)
    Return (^RBUF)
  }

  //
  // Mini Uart Clock Rate will be dynamically updated during boot
  // 0x4D 0x55 0x43 0x52 0xC 0x1000000 (Value must be > 16777215)
  //
  Name (MUCR, 0x1000000)

  Name (_DSD, Package ()
  {
    ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"), Package ()
    {
      Package (2) { "clock-frequency", MUCR },
    }
  })
}

//
// Multifunction serial bus device to support Bluetooth function.
//
Device(BTH0)
{
  Name (_HID, "BCM2EA6")
  Name (_CID, "BCM2EA6")

#if (RPI_MODEL == 4) && RESIDENT_VPU
  Name (BTST, Zero)

  // Power the mini UART before accessing its flow-control registers.
  PowerResource (BTPW, 0, 1)
  {
    Method (_STA, 0, NotSerialized) { Return (BTST) }

    Method (_ON, 0, Serialized)
    {
      // PCOK aborts _ON when the VPU rejects the request.
      \_SB.PCOK (\_SB.PCRQ (RPI_PCC_BT_ID, RPI_PCC_POWER_ON, Zero))
      Sleep (100) // Allow the controller to come out of reset.
      If (LNot (URIU)) {
        // Assert RTS after reset. Automatic RTS stays active across the
        // UART driver's MCR writes, so CTS is ready when Linux opens it.
        \_SB.GDV0.URTM.BRTS (One)
        Store (10, Local0)
        While (LAnd (Local0, LNot (\_SB.GDV0.URTM.CTSA))) {
          Sleep (10)
          Decrement (Local0)
        }
      }
      Store (One, BTST)
    }

    Method (_OFF, 0, Serialized)
    {
      // Complete _OFF on rejection too, as PCOF does, but keep reporting on.
      If (\_SB.PCRQ (RPI_PCC_BT_ID, RPI_PCC_POWER_OFF, Zero)) {
        Store (Zero, BTST)
        If (LNot (URIU)) {
          \_SB.GDV0.URTM.BRTS (Zero)
        }
        Sleep (100) // Hold the controller in reset before power-on.
      } Else {
        Debug = "VPU PCC Bluetooth power-off request failed"
      }
    }
  }

  Method (_PR0, 0, NotSerialized)
  {
    If (LNot (URIU)) {
      Return (Package () { \_SB.GDV0.URTM.MUPW, BTPW })
    }
    Return (Package () { BTPW })
  }
  Name (_PR3, Package () {})
#endif

  //
  // UART In Use will be dynamically updated during boot
  // 0x55 0x52 0x49 0x55 0xA 0x2 (Value must > 1)
  //
  Name (URIU, 0x2)

  Method (_STA)
  {
    Return (0xf)
  }

  //
  // Resource for URT0 (PL011)
  //
  Name (BTPL, ResourceTemplate ()
  {
    UARTSerialBus(
      115200,        // InitialBaudRate: in BPS
      ,              // BitsPerByte: default to 8 bits
      ,              // StopBits: Defaults to one bit
      BTH_UART_LINES, // LinesInUse
      ,              // IsBigEndian:
                    //   default to LittleEndian.
      ,              // Parity: Defaults to no parity
      BTH_UART_FLOW,  // FlowControl
      16,            // ReceiveBufferSize
      16,            // TransmitBufferSize
      "\\_SB.GDV0.URT0",  // ResourceSource:
                    //   UART bus controller name
      ,              // ResourceSourceIndex: assumed to be 0
      ,              // ResourceUsage: assumed to be
                    //   ResourceConsumer
      UAR0,          // DescriptorName: creates name
                    //   for offset of resource descriptor
    )                // Vendor data
  })

  //
  // Resource for URTM (miniUART)
  //
  Name (BTMN, ResourceTemplate ()
  {
    //
    // BT UART: ResourceSource will be dynamically updated to
    // either URT0 (PL011) or URTM (miniUART) during boot
    //
    UARTSerialBus(
      115200,        // InitialBaudRate: in BPS
      ,              // BitsPerByte: default to 8 bits
      ,              // StopBits: Defaults to one bit
      BTH_UART_LINES, // LinesInUse
      ,              // IsBigEndian:
                    //   default to LittleEndian.
      ,              // Parity: Defaults to no parity
      BTH_UART_FLOW,  // FlowControl
      16,            // ReceiveBufferSize
      16,            // TransmitBufferSize
      "\\_SB.GDV0.URTM",  // ResourceSource:
                    //   UART bus controller name
      ,              // ResourceSourceIndex: assumed to be 0
      ,              // ResourceUsage: assumed to be
                    //   ResourceConsumer
      UARM,          // DescriptorName: creates name
                    //   for offset of resource descriptor
    )                // Vendor data
  })

  Method (_CRS, 0x0, Serialized)
  {
    if (URIU == 0)
    {
      //
      // PL011 UART is configured for console output
      // Return Mini UART for Bluetooth
      //
      return (^BTMN)
    }
    else
    {
      //
      // Mini UART is configured for console output
      // Return PL011 UART for Bluetooth
      //
      return (^BTPL)
    }
  }
}
