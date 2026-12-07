/** @file
 *
 *  Secondary System Description Table (SSDT) for CSI1 Camera (Unicam1 + BSC0)
 *
 *  Installed conditionally by ConfigDxe only when a supported CSI1 camera
 *  sensor is detected at boot. CAMS is patched by ConfigDxe to the detected
 *  RPI_CAMERA_* ID; CMPW controls PM_CAM1, CM_CAM1, CAM_GPIO and BSC0 muxing
 *  through the resident VPU AML PCC subspace.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <IndustryStandard/Acpi.h>
#include <IndustryStandard/Bcm2836.h>

#include "AcpiTables.h"

DefinitionBlock (__FILE__, "SSDT", 5, "RPIFDN", "RPI4CAM1", 1)
{
  External (\_SB_.GDV0, DeviceObj)
  External (\_SB_.PCRQ, MethodObj)
  External (\_SB_.PCOK, MethodObj)
  External (\_SB_.PCOF, MethodObj)
  External (\_SB_.PCQS, MethodObj)

  Scope (\_SB_)
  {
    // Patched by ConfigDxe via PcdCameraSensor (DWordPrefix placeholder).
    Name (CAMS, 0x00010000)

#if (RPI_MODEL == 4) && RESIDENT_VPU
    RPI_PCC_POWER_RESOURCE (CMPW, RPI_PCC_CAM1_ID)

    // BSC0 (i2c0) routed to GPIO 44/45 (ALT1) on the Pi 4B CSI1 connector.
    Device (I2C0)
    {
      Name (_HID, "BCM2841")
      Name (_CID, "BCM2841")
      Name (_UID, 0)
      Name (_CCA, 0)

      Method (_STA)
      {
        Return (0xF)
      }

      Name (RBUF, ResourceTemplate ()
      {
        MEMORY32FIXED (ReadWrite, 0, BCM2711_I2C0_LENGTH, RMEM)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Shared) { BCM2836_I2C1_INTERRUPT }
      })

      Method (_CRS, 0x0, Serialized)
      {
        MEMORY32SETBASE (RBUF, RMEM, RBAS, BCM2711_I2C0_OFFSET)
        Return (^RBUF)
      }

      // OmniVision OV5647 (Raspberry Pi Camera Module v1) at I2C 0x36.
      Device (OV56)
      {
        Name (_HID, "PRP0001")
        Name (_UID, 0)

        Method (_STA)
        {
          If (LEqual (\_SB.CAMS, RPI_CAMERA_OV5647)) {
            Return (0xF)
          }
          Return (Zero)
        }

        Name (_PR0, Package () { \_SB.CMPW })
        Name (_PR3, Package () {})

        Name (_CRS, ResourceTemplate ()
        {
          I2cSerialBusV2 (
            0x0036,
            ControllerInitiated,
            100000,
            AddressingMode7Bit,
            "\\_SB.I2C0",
            0x00,
            ResourceConsumer,
            ,
            Exclusive,
          )
        })

        Name (_DSD, Package ()
        {
          ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
          Package () {
            Package (2) { "compatible", "ovti,ov5647" },
            Package (2) { "clock-frequency", 25000000 },
          },
          ToUUID ("dbb8e3e6-5886-4ba6-8795-1319f52a966b"),
          Package () {
            Package (2) { "port@0", "PRT0" },
          },
        })

        Name (PRT0, Package ()
        {
          ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
          Package () {
            Package (2) { "reg", 0 },
          },
          ToUUID ("dbb8e3e6-5886-4ba6-8795-1319f52a966b"),
          Package () {
            Package (2) { "endpoint@0", "EP00" },
          },
        })

        Name (EP00, Package ()
        {
          ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
          Package () {
            Package (2) { "reg", 0 },
            Package (2) { "remote-endpoint", "\\_SB.GDV0.CAM1.EP00" },
            Package (2) { "data-lanes", Package () { 1, 2 } },
            Package (2) { "clock-noncontinuous", 1 },
          },
        })
      }

      // Sony IMX219 (Raspberry Pi Camera Module v2) at I2C 0x10.
      Device (I219)
      {
        Name (_HID, "PRP0001")
        Name (_UID, 1)

        Method (_STA)
        {
          If (LEqual (\_SB.CAMS, RPI_CAMERA_IMX219)) {
            Return (0xF)
          }
          Return (Zero)
        }

        Name (_PR0, Package () { \_SB.CMPW })
        Name (_PR3, Package () {})

        Name (_CRS, ResourceTemplate ()
        {
          I2cSerialBusV2 (
            0x0010,
            ControllerInitiated,
            100000,
            AddressingMode7Bit,
            "\\_SB.I2C0",
            0x00,
            ResourceConsumer,
            ,
            Exclusive,
          )
        })

        Name (_DSD, Package ()
        {
          ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
          Package () {
            Package (2) { "compatible", "sony,imx219" },
            Package (2) { "clock-frequency", 24000000 },
          },
          ToUUID ("dbb8e3e6-5886-4ba6-8795-1319f52a966b"),
          Package () {
            Package (2) { "port@0", "PRT0" },
          },
        })

        Name (PRT0, Package ()
        {
          ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
          Package () {
            Package (2) { "reg", 0 },
          },
          ToUUID ("dbb8e3e6-5886-4ba6-8795-1319f52a966b"),
          Package () {
            Package (2) { "endpoint@0", "EP00" },
          },
        })

        Name (EP00, Package ()
        {
          ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
          Package () {
            Package (2) { "reg", 0 },
            Package (2) { "remote-endpoint", "\\_SB.GDV0.CAM1.EP00" },
            Package (2) { "data-lanes", Package () { 1, 2 } },
            Package (2) { "clock-noncontinuous", 1 },
            Package (2) { "link-frequencies", Package () { 456000000 } },
          },
        })
      }

      // Sony IMX477 (Raspberry Pi High Quality Camera) at I2C 0x1A.
      Device (I477)
      {
        Name (_HID, "PRP0001")
        Name (_UID, 2)

        Method (_STA)
        {
          If (LEqual (\_SB.CAMS, RPI_CAMERA_IMX477)) {
            Return (0xF)
          }
          Return (Zero)
        }

        Name (_PR0, Package () { \_SB.CMPW })
        Name (_PR3, Package () {})

        Name (_CRS, ResourceTemplate ()
        {
          I2cSerialBusV2 (
            0x001A,
            ControllerInitiated,
            100000,
            AddressingMode7Bit,
            "\\_SB.I2C0",
            0x00,
            ResourceConsumer,
            ,
            Exclusive,
          )
        })

        Name (_DSD, Package ()
        {
          ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
          Package () {
            Package (2) { "compatible", "sony,imx477" },
            Package (2) { "clock-frequency", 24000000 },
          },
          ToUUID ("dbb8e3e6-5886-4ba6-8795-1319f52a966b"),
          Package () {
            Package (2) { "port@0", "PRT0" },
          },
        })

        Name (PRT0, Package ()
        {
          ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
          Package () {
            Package (2) { "reg", 0 },
          },
          ToUUID ("dbb8e3e6-5886-4ba6-8795-1319f52a966b"),
          Package () {
            Package (2) { "endpoint@0", "EP00" },
          },
        })

        Name (EP00, Package ()
        {
          ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
          Package () {
            Package (2) { "reg", 0 },
            Package (2) { "remote-endpoint", "\\_SB.GDV0.CAM1.EP00" },
            Package (2) { "data-lanes", Package () { 1, 2 } },
            Package (2) { "clock-noncontinuous", 1 },
            Package (2) { "link-frequencies", Package () { 450000000 } },
          },
        })
      }

      // Sony IMX708 (Raspberry Pi Camera Module 3) at I2C 0x1A.
      Device (I708)
      {
        Name (_HID, "PRP0001")
        Name (_UID, 3)

        Method (_STA)
        {
          If (LEqual (\_SB.CAMS, RPI_CAMERA_IMX708)) {
            Return (0xF)
          }
          Return (Zero)
        }

        Name (_PR0, Package () { \_SB.CMPW })
        Name (_PR3, Package () {})

        Name (_CRS, ResourceTemplate ()
        {
          I2cSerialBusV2 (
            0x001A,
            ControllerInitiated,
            100000,
            AddressingMode7Bit,
            "\\_SB.I2C0",
            0x00,
            ResourceConsumer,
            ,
            Exclusive,
          )
        })

        Name (_DSD, Package ()
        {
          ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
          Package () {
            Package (2) { "compatible", "sony,imx708" },
            Package (2) { "clock-frequency", 24000000 },
          },
          ToUUID ("dbb8e3e6-5886-4ba6-8795-1319f52a966b"),
          Package () {
            Package (2) { "port@0", "PRT0" },
          },
        })

        Name (PRT0, Package ()
        {
          ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
          Package () {
            Package (2) { "reg", 0 },
          },
          ToUUID ("dbb8e3e6-5886-4ba6-8795-1319f52a966b"),
          Package () {
            Package (2) { "endpoint@0", "EP00" },
          },
        })

        Name (EP00, Package ()
        {
          ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
          Package () {
            Package (2) { "reg", 0 },
            Package (2) { "remote-endpoint", "\\_SB.GDV0.CAM1.EP00" },
            Package (2) { "data-lanes", Package () { 1, 2 } },
            Package (2) { "clock-noncontinuous", 1 },
            Package (2) { "link-frequencies", Package () { 450000000 } },
          },
        })
      }

      // Sony IMX296 (Raspberry Pi Global Shutter Camera) at I2C 0x1A.
      Device (I296)
      {
        Name (_HID, "PRP0001")
        Name (_UID, 4)

        Method (_STA)
        {
          If (LEqual (\_SB.CAMS, RPI_CAMERA_IMX296)) {
            Return (0xF)
          }
          Return (Zero)
        }

        Name (_PR0, Package () { \_SB.CMPW })
        Name (_PR3, Package () {})

        Name (_CRS, ResourceTemplate ()
        {
          I2cSerialBusV2 (
            0x001A,
            ControllerInitiated,
            100000,
            AddressingMode7Bit,
            "\\_SB.I2C0",
            0x00,
            ResourceConsumer,
            ,
            Exclusive,
          )
        })

        Name (_DSD, Package ()
        {
          ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
          Package () {
            Package (2) { "compatible", "sony,imx296" },
            Package (2) { "clock-frequency", 54000000 },
          },
          ToUUID ("dbb8e3e6-5886-4ba6-8795-1319f52a966b"),
          Package () {
            Package (2) { "port@0", "PRT0" },
          },
        })

        Name (PRT0, Package ()
        {
          ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
          Package () {
            Package (2) { "reg", 0 },
          },
          ToUUID ("dbb8e3e6-5886-4ba6-8795-1319f52a966b"),
          Package () {
            Package (2) { "endpoint@0", "EP00" },
          },
        })

        Name (EP00, Package ()
        {
          ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
          Package () {
            Package (2) { "reg", 0 },
            Package (2) { "remote-endpoint", "\\_SB.GDV0.CAM1.EP00" },
            Package (2) { "data-lanes", Package () { 1 } },
          },
        })
      }

      // OmniVision OV9281/OV9282 (Global Shutter Camera) at I2C 0x60.
      Device (OV92)
      {
        Name (_HID, "PRP0001")
        Name (_UID, 5)

        Method (_STA)
        {
          If (LEqual (\_SB.CAMS, RPI_CAMERA_OV9282)) {
            Return (0xF)
          }
          Return (Zero)
        }

        Name (_PR0, Package () { \_SB.CMPW })
        Name (_PR3, Package () {})

        Name (_CRS, ResourceTemplate ()
        {
          I2cSerialBusV2 (
            0x0060,
            ControllerInitiated,
            100000,
            AddressingMode7Bit,
            "\\_SB.I2C0",
            0x00,
            ResourceConsumer,
            ,
            Exclusive,
          )
        })

        Name (_DSD, Package ()
        {
          ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
          Package () {
            Package (2) { "compatible", "ovti,ov9282" },
            Package (2) { "clock-frequency", 24000000 },
          },
          ToUUID ("dbb8e3e6-5886-4ba6-8795-1319f52a966b"),
          Package () {
            Package (2) { "port@0", "PRT0" },
          },
        })

        Name (PRT0, Package ()
        {
          ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
          Package () {
            Package (2) { "reg", 0 },
          },
          ToUUID ("dbb8e3e6-5886-4ba6-8795-1319f52a966b"),
          Package () {
            Package (2) { "endpoint@0", "EP00" },
          },
        })

        Name (EP00, Package ()
        {
          ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
          Package () {
            Package (2) { "reg", 0 },
            Package (2) { "remote-endpoint", "\\_SB.GDV0.CAM1.EP00" },
            Package (2) { "data-lanes", Package () { 1, 2 } },
            Package (2) { "clock-noncontinuous", 1 },
            Package (2) { "link-frequencies", Package () { 400000000 } },
          },
        })
      }
    }
#endif
  }

#if (RPI_MODEL == 4) && RESIDENT_VPU
  // Place CAM1 under GDV0 so it inherits the 1 GB / 0xC0000000 VPU _DMA window.
  Scope (\_SB_.GDV0)
  {
    // BCM2711 Unicam1 MIPI CSI-2 receiver (CSI1 connector).
    Device (CAM1)
    {
      Name (_HID, "PRP0001")
      Name (_UID, 1)
      Name (_CCA, 0)

      Method (_STA)
      {
        Return (0xF)
      }

      Name (_PR0, Package () { \_SB.CMPW })
      Name (_PR3, Package () {})

      Name (RBUF, ResourceTemplate ()
      {
        MEMORY32FIXED (ReadWrite, 0, BCM2711_UNICAM1_LENGTH, UMEM)
        MEMORY32FIXED (ReadWrite, 0, BCM2711_UNICAM_CMI_LENGTH, CMEM)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { BCM2711_UNICAM1_INTERRUPT }
      })

      Method (_CRS, 0x0, Serialized)
      {
        MEMORY32SETBASE (RBUF, UMEM, UBAS, BCM2711_UNICAM1_OFFSET)
        MEMORY32SETBASE (RBUF, CMEM, CBAS, BCM2711_UNICAM_CMI_OFFSET)
        Return (^RBUF)
      }

      Name (_DSD, Package ()
      {
        ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
          Package (2) { "compatible", "brcm,bcm2835-unicam" },
          Package (2) { "brcm,num-data-lanes", 2 },
        },
        ToUUID ("dbb8e3e6-5886-4ba6-8795-1319f52a966b"),
        Package () {
          Package (2) { "port@0", "PRT0" },
        },
      })

      Name (PRT0, Package ()
      {
        ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
          Package (2) { "reg", 0 },
        },
        ToUUID ("dbb8e3e6-5886-4ba6-8795-1319f52a966b"),
        Package () {
          Package (2) { "endpoint@0", "EP00" },
        },
      })

      Method (EP00, 0, NotSerialized)
      {
        If (LEqual (\_SB.CAMS, RPI_CAMERA_IMX219)) {
          Return (Package () {
            ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
            Package () {
              Package (2) { "reg", 0 },
              Package (2) { "remote-endpoint", "\\_SB.I2C0.I219.EP00" },
              Package (2) { "data-lanes", Package () { 1, 2 } },
            },
          })
        }
        If (LEqual (\_SB.CAMS, RPI_CAMERA_IMX477)) {
          Return (Package () {
            ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
            Package () {
              Package (2) { "reg", 0 },
              Package (2) { "remote-endpoint", "\\_SB.I2C0.I477.EP00" },
              Package (2) { "data-lanes", Package () { 1, 2 } },
            },
          })
        }
        If (LEqual (\_SB.CAMS, RPI_CAMERA_IMX708)) {
          Return (Package () {
            ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
            Package () {
              Package (2) { "reg", 0 },
              Package (2) { "remote-endpoint", "\\_SB.I2C0.I708.EP00" },
              Package (2) { "data-lanes", Package () { 1, 2 } },
            },
          })
        }
        If (LEqual (\_SB.CAMS, RPI_CAMERA_IMX296)) {
          Return (Package () {
            ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
            Package () {
              Package (2) { "reg", 0 },
              Package (2) { "remote-endpoint", "\\_SB.I2C0.I296.EP00" },
              Package (2) { "data-lanes", Package () { 1 } },
            },
          })
        }
        If (LEqual (\_SB.CAMS, RPI_CAMERA_OV9282)) {
          Return (Package () {
            ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
            Package () {
              Package (2) { "reg", 0 },
              Package (2) { "remote-endpoint", "\\_SB.I2C0.OV92.EP00" },
              Package (2) { "data-lanes", Package () { 1, 2 } },
            },
          })
        }
        Return (Package () {
          ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
          Package () {
            Package (2) { "reg", 0 },
            Package (2) { "remote-endpoint", "\\_SB.I2C0.OV56.EP00" },
            Package (2) { "data-lanes", Package () { 1, 2 } },
          },
        })
      }
    }
#endif
  }
}
