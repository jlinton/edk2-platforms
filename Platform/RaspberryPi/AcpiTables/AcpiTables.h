/** @file
 *
 *  RPi defines for constructing ACPI tables
 *
 *  Copyright (c) 2020, Pete Batard <pete@akeo.ie>
 *  Copyright (c) 2019, ARM Ltd. All rights reserved.
 *  Copyright (c) 2018, Andrei Warkentin <andrey.warkentin@gmail.com>
 *  Copyright (c) Microsoft Corporation. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef __ACPITABLES_H__
#define __ACPITABLES_H__

#include <IndustryStandard/Acpi.h>

// Resident VPU PCC shared memory and ARM-to-VPU doorbell 2.
#define RPI_PCC_CPPC_BASE  0x37850000
#define RPI_PCC_FAN_ID     1
#define RPI_PCC_WLAN_ID    2
#define RPI_PCC_BT_ID      3
// Device power on the AML subspace: PCRQ (Id, RPI_PCC_POWER_ON/OFF, 0) and
// PCQS (Id), which returns the firmware's view of the device's state.
#define RPI_PCC_GENET_ID   4  // GENET 250 MHz and 125 MHz clocks
#define RPI_PCC_SD_ID      5  // SD card supply and EMMC2 clock
#define RPI_PCC_AUDIO_ID   6  // analogue audio LDO
#define RPI_PCC_PCIE_ID    7  // PCIe, the VL805 (USB) and the Ethernet PHY's reset
#define RPI_PCC_V3D_ID     8  // V3D clock, reset and AXI bridges
// Firmware TPM on VPU core 1: PCRQ (RPI_PCC_TPM_ID, RPI_PCC_TPM_START, 0)
// wakes it to serve the CRB start just written (SsdtFtpm.asl).
#define RPI_PCC_TPM_ID     9
#define RPI_PCC_TPM_START  0x10
#define RPI_PCC_USB_ID     10 // DWC2 USB 2.0 OTG PHY and clock
#define RPI_PCC_CAM1_ID    11 // CSI1 (Unicam1) power domain, LP clock, CAM_GPIO and BSC0 mux

#define RPI_CAMERA_NONE    0
#define RPI_CAMERA_OV5647  1
#define RPI_CAMERA_IMX219  2
#define RPI_CAMERA_IMX477  3
#define RPI_CAMERA_IMX708  4
#define RPI_CAMERA_IMX296  5
#define RPI_CAMERA_OV9282  6
#define RPI_PCC_POWER_ON   1
#define RPI_PCC_POWER_OFF  2
#define RPI_PCC_POWER_STATE 3
#define RPI_PCC_POWER_RESET 4
// Data word of RPI_PCC_PCIE_ID ON and OFF: how the OS sees the bus.
#define RPI_PCC_PCIE_ROOT_BRIDGE   0  // PCI0: the OS re-enumerates
#define RPI_PCC_PCIE_PLATFORM_XHCI 1  // XHC0: the firmware restores the bus

// A power resource whose state lives in the resident VPU firmware.
#define RPI_PCC_POWER_RESOURCE(Name, Id)                                       \
  PowerResource (Name, 0, 0)                                                   \
  {                                                                            \
    Method (_STA, 0, NotSerialized) { Return (\_SB.PCQS (Id)) }                \
    Method (_ON, 0, NotSerialized)                                             \
    {                                                                          \
      \_SB.PCOK (\_SB.PCRQ (Id, RPI_PCC_POWER_ON, Zero))                       \
    }                                                                          \
    Method (_OFF, 0, NotSerialized) { \_SB.PCOF (Id, Zero) }                   \
  }

#define RPI_PCC_DOORBELL   0xFE00B848
#define RPI_PCC_BYTES      24
#define RPI_PCC_CPPC_IRQ   73

// Extended initiator subspace for AML and its independent completion IRQ.
#define RPI_PCC_AML_ID     1
#define RPI_PCC_AML_BASE   0x37850180
#define RPI_PCC_AML_BYTES  24
#define RPI_PCC_AML_STATUS 0x37850198
#define RPI_PCC_AML_DOORBELL 0xFE00B84C
#define RPI_PCC_ACK        0xFE00B3F4
#define RPI_PCC_IRQ        72

// Dedicated Type 3 header and interrupt. RX messages are polled in AMP RAM.
#define RPI_VIRTIO_PCC_ID     2
#define RPI_VIRTIO_PCC_IRQ    74
#define RPI_VIRTIO_PCC_BASE   0x37850400
#define RPI_VIRTIO_PCC_BYTES  20
#define RPI_VIRTIO_PCC_STATUS 0x37850410
#define RPI_VIRTIO_AMP_BASE   0x37860000
#define RPI_VIRTIO_AMP_BYTES  0x2000
#define RPI_VIRTIO_FB_BASE    0x38000000
#define RPI_VIRTIO_FB_BYTES   0x08000000

// Generic Event Device doorbell, cleared by reading.
#define RPI_GED_DOORBELL   0xFE00B844
#define RPI_GED_IRQ        67
#define RPI_GED_PENDING    4
// Event counts kept by the VPU, one 32-bit word per kind of event:
// hardware error records, then temperature changes.
#define RPI_GED_EVENTS     0x37850210

// Hardware error reports from the VPU (HEST generic error source): a cell
// holding the address of the error status block, and the block's size.
#define RPI_GHES_ADDRESS   0x37850200
#define RPI_GHES_BYTES     0x100

// The ASL compiler can't perform arithmetic on MEMORY32FIXED ()
// parameters so you can't pass a constant like BASE + OFFSET.
// We therefore define a macro that can perform arithmetic base
// address update with an offset.
#define MEMORY32SETBASE(BufName, MemName, VarName, Offset)       \
    CreateDwordField (^BufName, ^MemName._BAS, VarName)          \
    Add (BCM2836_SOC_REGISTERS, Offset, VarName)

#define EFI_ACPI_OEM_ID                       {'R','P','I','F','D','N'}
#if (RPI_MODEL == 3)
#define EFI_ACPI_OEM_TABLE_ID                 SIGNATURE_64 ('R','P','I','3',' ',' ',' ',' ')
#elif (RPI_MODEL == 4)
#define EFI_ACPI_OEM_TABLE_ID                 SIGNATURE_64 ('R','P','I','4',' ',' ',' ',' ')
#endif
#define EFI_ACPI_OEM_REVISION                 0x00000200
#define EFI_ACPI_CREATOR_ID                   SIGNATURE_32 ('E','D','K','2')
#define EFI_ACPI_CREATOR_REVISION             0x00000300

#define EFI_ACPI_VENDOR_ID                    SIGNATURE_32 ('R','P','I','F')

// A macro to initialise the common header part of EFI ACPI tables as defined by
// EFI_ACPI_DESCRIPTION_HEADER structure.
#define ACPI_HEADER(Signature, Type, Revision) {                  \
    Signature,                      /* UINT32  Signature */       \
    sizeof (Type),                  /* UINT32  Length */          \
    Revision,                       /* UINT8   Revision */        \
    0,                              /* UINT8   Checksum */        \
    EFI_ACPI_OEM_ID,                /* UINT8   OemId[6] */        \
    EFI_ACPI_OEM_TABLE_ID,          /* UINT64  OemTableId */      \
    EFI_ACPI_OEM_REVISION,          /* UINT32  OemRevision */     \
    EFI_ACPI_CREATOR_ID,            /* UINT32  CreatorId */       \
    EFI_ACPI_CREATOR_REVISION       /* UINT32  CreatorRevision */ \
  }

#define EFI_ACPI_CSRT_REVISION                0x00000005
#define EFI_ACPI_CSRT_DEVICE_ID_DMA           0x00000009 // Fixed id
#define EFI_ACPI_CSRT_RESOURCE_ID_IN_DMA_GRP  0x0 // Count up from 0

#define RPI_DMA_CHANNEL_COUNT                 10 // All 10 DMA channels are listed, including the reserved ones
#define RPI_DMA_USED_CHANNEL_COUNT            5  // Use 5 DMA channels

#if (RPI_MODEL == 3)
#define RPI_SYSTEM_TIMER_BASE_ADDRESS         0x4000001C
#elif (RPI_MODEL == 4)
#define RPI_SYSTEM_TIMER_BASE_ADDRESS         0xFF80001C
#endif

#define EFI_ACPI_6_3_CSRT_REVISION            0x00000000

typedef enum
{
  EFI_ACPI_CSRT_RESOURCE_TYPE_RESERVED,           // 0
  EFI_ACPI_CSRT_RESOURCE_TYPE_INTERRUPT,          // 1
  EFI_ACPI_CSRT_RESOURCE_TYPE_TIMER,              // 2
  EFI_ACPI_CSRT_RESOURCE_TYPE_DMA,                // 3
  EFI_ACPI_CSRT_RESOURCE_TYPE_CACHE,              // 4
}
CSRT_RESOURCE_TYPE;

typedef enum
{
  EFI_ACPI_CSRT_RESOURCE_SUBTYPE_DMA_CHANNEL,     // 0
  EFI_ACPI_CSRT_RESOURCE_SUBTYPE_DMA_CONTROLLER   // 1
}
CSRT_DMA_SUBTYPE;

//------------------------------------------------------------------------
// CSRT Resource Group header 24 bytes long
//------------------------------------------------------------------------
typedef struct
{
  UINT32 Length;                  // Length
  UINT32 VendorID;                // 4 bytes
  UINT32 SubVendorId;             // 4 bytes
  UINT16 DeviceId;                // 2 bytes
  UINT16 SubdeviceId;             // 2 bytes
  UINT16 Revision;                // 2 bytes
  UINT16 Reserved;                // 2 bytes
  UINT32 SharedInfoLength;        // 4 bytes
} EFI_ACPI_6_3_CSRT_RESOURCE_GROUP_HEADER;

//------------------------------------------------------------------------
// CSRT Resource Descriptor 12 bytes total
//------------------------------------------------------------------------
typedef struct
{
  UINT32 Length;                  // 4 bytes
  UINT16 ResourceType;            // 2 bytes
  UINT16 ResourceSubType;         // 2 bytes
  UINT32 UID;                     // 4 bytes
} EFI_ACPI_6_3_CSRT_RESOURCE_DESCRIPTOR_HEADER;

//------------------------------------------------------------------------
// Interrupts. These are specific to each platform
//------------------------------------------------------------------------
#if (RPI_MODEL == 3)
#define BCM2836_V3D_BUS_INTERRUPT               0x2A
#define BCM2836_DMA_INTERRUPT                   0x3B
#define BCM2836_SPI1_INTERRUPT                  0x3D
#define BCM2836_SPI2_INTERRUPT                  0x3D
#define BCM2836_HVS_INTERRUPT                   0x41
#define BCM2836_HDMI0_INTERRUPT                 0x48
#define BCM2836_HDMI1_INTERRUPT                 0x49
#define BCM2836_PV2_INTERRUPT                   0x4A
#define BCM2836_PV0_INTERRUPT                   0x4D
#define BCM2836_PV1_INTERRUPT                   0x4E
#define BCM2836_MBOX_INTERRUPT                  0x61
#define BCM2836_VCHIQ_INTERRUPT                 0x62
#define BCM2386_GPIO_INTERRUPT0                 0x51
#define BCM2386_GPIO_INTERRUPT1                 0x52
#define BCM2386_GPIO_INTERRUPT2                 0x53
#define BCM2386_GPIO_INTERRUPT3                 0x54
#define BCM2836_I2C1_INTERRUPT                  0x55
#define BCM2836_I2C2_INTERRUPT                  0x55
#define BCM2836_SPI0_INTERRUPT                  0x56
#define BCM2836_USB_INTERRUPT                   0x29
#define BCM2836_SDHOST_INTERRUPT                0x58
#define BCM2836_MMCHS1_INTERRUPT                0x5E
#define BCM2836_MINI_UART_INTERRUPT             0x3D
#define BCM2836_PL011_UART_INTERRUPT            0x59
#elif (RPI_MODEL == 4)
#define BCM2711_V3D_HUB_BASE                    0xFEC00000
#define BCM2711_V3D_CORE0_BASE                  0xFEC04000
#define BCM2711_V3D_REG_LENGTH                  0x00004000
#define BCM2711_V3D_INTERRUPT                   106 // GIC SPI 74
#define BCM2711_I2C0_OFFSET                     0x00205000
#define BCM2711_I2C0_LENGTH                     0x00000020
#define BCM2711_UNICAM1_OFFSET                  0x00801000
#define BCM2711_UNICAM1_LENGTH                  0x00000800
#define BCM2711_UNICAM_CMI_OFFSET               0x00802004
#define BCM2711_UNICAM_CMI_LENGTH               0x00000004
#define BCM2711_UNICAM1_INTERRUPT               135 // GIC SPI 103 (VC IRQ 39)
#define BCM2836_V3D_BUS_INTERRUPT               0x2A
#define BCM2836_DMA_INTERRUPT                   0x3B
#define BCM2836_SPI1_INTERRUPT                  0x7D
#define BCM2836_SPI2_INTERRUPT                  0x7D
#define BCM2836_HVS_INTERRUPT                   0x41
#define BCM2836_HDMI0_INTERRUPT                 0x48
#define BCM2836_HDMI1_INTERRUPT                 0x49
#define BCM2836_PV2_INTERRUPT                   0x4A
#define BCM2836_PV0_INTERRUPT                   0x4D
#define BCM2836_PV1_INTERRUPT                   0x4E
#define BCM2836_MBOX_INTERRUPT                  0x41
#define BCM2836_VCHIQ_INTERRUPT                 0x42
#define BCM2386_GPIO_INTERRUPT0                 0x91
#define BCM2386_GPIO_INTERRUPT1                 0x92
#define BCM2386_GPIO_INTERRUPT2                 0x93
#define BCM2386_GPIO_INTERRUPT3                 0x94
#define BCM2836_I2C1_INTERRUPT                  0x95
#define BCM2836_I2C2_INTERRUPT                  0x95
#define BCM2836_SPI0_INTERRUPT                  0x96
#define BCM2836_USB_INTERRUPT                   0x69
#define BCM2836_SDHOST_INTERRUPT                0x98
#define BCM2836_MMCHS1_INTERRUPT                0x9E
#define BCM2836_MINI_UART_INTERRUPT             0x7D
#define BCM2836_PL011_UART_INTERRUPT            0x99
#define GENET_INTERRUPT0                        0xBD
#define GENET_INTERRUPT1                        0xBE
#endif

#endif // __ACPITABLES_H__
