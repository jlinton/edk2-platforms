/** @file
 *
 *  Copyright (c) 2018, Andrei Warkentin <andrey.warkentin@gmail.com>
 *  Copyright (c) 2006-2014, Intel Corporation. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Base.h>

#include <IndustryStandard/Bcm2836.h>
#include <IndustryStandard/Bcm2836Gpio.h>

#include <Protocol/DevicePath.h>
#include <Protocol/FirmwareVolumeBlock.h>
#include <Protocol/RpiFirmware.h>
#include <Protocol/RpiBootFlash.h>

#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/DxeServicesTableLib.h>
#include <Library/GpioLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>

#include <Guid/EventGroup.h>
#include <Guid/VariableFormat.h>

#include "VarBlockService.h"

#define EFI_FVB2_STATUS \
          (EFI_FVB2_READ_STATUS | EFI_FVB2_WRITE_STATUS | EFI_FVB2_LOCK_STATUS)

EFI_FW_VOL_INSTANCE *mFvInstance;

FV_MEMMAP_DEVICE_PATH mFvMemmapDevicePathTemplate = {
  {
    {
      HARDWARE_DEVICE_PATH,
      HW_MEMMAP_DP,
      {
        (UINT8)(sizeof (MEMMAP_DEVICE_PATH)),
        (UINT8)(sizeof (MEMMAP_DEVICE_PATH) >> 8)
      }
    },
    EfiMemoryMappedIO,
    (EFI_PHYSICAL_ADDRESS)0,
    (EFI_PHYSICAL_ADDRESS)0,
  },
  {
    END_DEVICE_PATH_TYPE,
    END_ENTIRE_DEVICE_PATH_SUBTYPE,
    {
      END_DEVICE_PATH_LENGTH,
      0
    }
  }
};

FV_PIWG_DEVICE_PATH mFvPIWGDevicePathTemplate = {
  {
    {
      MEDIA_DEVICE_PATH,
      MEDIA_PIWG_FW_VOL_DP,
      {
        (UINT8)(sizeof (MEDIA_FW_VOL_DEVICE_PATH)),
        (UINT8)(sizeof (MEDIA_FW_VOL_DEVICE_PATH) >> 8)
      }
    },
    { 0 }
  },
  {
    END_DEVICE_PATH_TYPE,
    END_ENTIRE_DEVICE_PATH_SUBTYPE,
    {
      END_DEVICE_PATH_LENGTH,
      0
    }
  }
};

EFI_FW_VOL_BLOCK_DEVICE mFvbDeviceTemplate = {
  NULL,
  {
    FvbProtocolGetAttributes,
    FvbProtocolSetAttributes,
    FvbProtocolGetPhysicalAddress,
    FvbProtocolGetBlockSize,
    FvbProtocolRead,
    FvbProtocolWrite,
    FvbProtocolEraseBlocks,
    NULL
  }
};

/*
 * This is a derived approximation for the number of BCM2835_SPI_CS
 * register reads that can be accomplished in 1US on a bcm2711.
 */
#define SPI_CS_READS_PER_US 25
#define SPI_FLASH_PAGE_SIZE 256
#define SPI_FLASH_SECTOR_SIZE SIZE_4KB
#define SPI_FLASH_STATUS_BUSY BIT0
#define SPI_FLASH_STATUS_WEL  BIT1
#define SPI_FLASH_PROGRAM_TIMEOUT_US 100000
#define SPI_FLASH_ERASE_TIMEOUT_US   2000000

STATIC
VOID
SpiDelay (
    IN UINTN micro_sec
    )
/*++

  Routine Description:
     Delay loop based on how fast we can read SPI controller
     state rather than a hardcoded delay since we are a runtime
     service.

  Arguments:
     micro_sec          - Approximate number of micro seconds to delay.

  Returns:
--*/
{
  UINT32 looping;
  for (looping = 0; looping < micro_sec; looping++) {
    UINT32 looping2;
    //
    // RPi4 does about 25 reg reads per micro second
    //
    for (looping2 = 0; looping2 < SPI_CS_READS_PER_US; looping2++) {
      MmioRead32 (mFvInstance->SpiBase+BCM2835_SPI_CS);
    }
  }
}

STATIC
INT32
DoSpiCommand (
    UINT8 *Buffer,
    UINTN in_len,
    UINTN out_len)
/*++

  Routine Description:
     Read and/or Write data on the SPI bus. A buffer with
     data to write/read is passed and this routine then writes
     out_len data on the SPI bus, and reads in_len data back
     into the buffer starting at the first location. Obviously
     this means that the buffer must be greater than the largest
     of in_len or out_len

  Arguments:
     in_len      - bytes to read from the SPI to buffer
     out_len     - bytes to write on the SPI from buffer

  Returns:
     Number of bytes read into buffer, or -1 on a controller timeout.
--*/
{
  UINTN cur_byte;
  INT32 ret = 0;

  MmioWrite32 (mFvInstance->SpiBase + BCM2835_SPI_CS,
               BCM2835_SPI_CS_CLEAR_RX | BCM2835_SPI_CS_CLEAR_TX);
  MmioWrite32 (mFvInstance->SpiBase + BCM2835_SPI_CS, BCM2835_SPI_CS_TA);

  for (cur_byte = 0 ;cur_byte < in_len + out_len; cur_byte++)
  {
    int loop = 10000*SPI_CS_READS_PER_US;

    while ((MmioRead32 (mFvInstance->SpiBase + BCM2835_SPI_CS) & BCM2835_SPI_CS_TXD) == 0) {
      loop--;
      if (loop == 0) {
        DEBUG ((DEBUG_ERROR, "Write timeout %X\n", MmioRead32 (mFvInstance->SpiBase+BCM2835_SPI_CS)));
        ret = -1;
        goto Done;
      }
    }

    if (cur_byte < out_len) {
      MmioWrite32 (mFvInstance->SpiBase + BCM2835_SPI_FIFO, Buffer[cur_byte]);
    } else {
      MmioWrite32 (mFvInstance->SpiBase + BCM2835_SPI_FIFO, 0);
    }

    loop = 10000 * SPI_CS_READS_PER_US;
    while ((MmioRead32 (mFvInstance->SpiBase + BCM2835_SPI_CS) & BCM2835_SPI_CS_RXD) == 0) {
      loop--;
      if (loop == 0) {
        DEBUG ((DEBUG_ERROR, "Read timeout %X\n", MmioRead32 (mFvInstance->SpiBase+BCM2835_SPI_CS)));
        ret = -1;
        goto Done;
      }
    }

    if (cur_byte < out_len) {
      MmioRead32 (mFvInstance->SpiBase + BCM2835_SPI_FIFO);
    } else {
      ret++;
      Buffer[cur_byte - out_len] = MmioRead32 (mFvInstance->SpiBase + BCM2835_SPI_FIFO);
    }
  }

Done:
  MmioWrite32 (mFvInstance->SpiBase + BCM2835_SPI_CS, 0);

  SpiDelay (1); //wait for /CS to settle

  return ret;
}

#if ((RPI_MODEL == 4) && (SPI_VARIABLES))
STATIC
INT32
ReadDeviceId (VOID)
/*++

  Routine Description:
     Sends the SPI device identification command then checks to see
     if it's a recognized flash chip (Winbond, Puya, GigaDevice),
     and returns the expected capacity.

  Arguments:

  Returns:
     Capacity of attached device
--*/
{
  UINT8 Buffer[32];
  Buffer[0] = 0x9F;

  if (DoSpiCommand (Buffer, 3, 1) != 3) {
    return 0;
  }
  DEBUG ((DEBUG_INFO, "ReadDeviceId %02X %02X %02X\n",
          Buffer[0], Buffer[1], Buffer[2]));

  // Winbond (0xEF 0x30), Puya (0x85 0x20), GigaDevice (0xC8 0x40)
  if ((Buffer[0] == 0xEF && Buffer[1] == 0x30) ||
      (Buffer[0] == 0x85 && Buffer[1] == 0x20) ||
      (Buffer[0] == 0xC8 && Buffer[1] == 0x40)) {
    if (Buffer[2] >= 0x11 && Buffer[2] <= 0x18) {
      return 1 << Buffer[2];
    }
  }

  return 0;
}

#endif

STATIC
INT32
ReadSpi (
    UINT32 Addr,
    UINT8 *Buffer,
    UINT32 Len)
/*++

  Routine Description:
     Reads Len bytes of data at flash Addr into Buffer

  Arguments:
     Addr    -  Flash device address
     Buffer  -  Buffer where data is returned, this
                buffer must be at least 5 bytes long to
                hold the command.
     Len     -  Number of bytes to read into Buffer

  Returns:
     Number of bytes read
--*/
{
  INT32 ret;
  Buffer[0] = 0x0B; //send read data
  Buffer[1] = (Addr >> 16) & 0xFF; // address MSB
  Buffer[2] = (Addr >> 8) & 0xFF;  //
  Buffer[3] = Addr & 0xFF;         // address LSB
  Buffer[4] = 0;

  ret = DoSpiCommand (Buffer, Len, 5);
  return ret;
}

#if ((RPI_MODEL == 4) && (SPI_VARIABLES))
STATIC
UINT32
WalkFlashVolume (VOID)
/*++

  Routine Description:
     Walk the RPi's SPI flash volume to determine if there is
     free space we may consume as the backing store for a UEFI
     variable store volume. This is fairly safe as the entire volume
     can be recovered using the Raspberry Pi OS image tool to create
     an EEPROM update disk. We aren't going to bother to
     attempt to contain it in their volume format, rather hiding in
     the free/unclaimed space. If this space is corrupted via an update
     done outside of our control, we will fallback to the original
     RPI_EFI.FD variables. AKA we should never really be worse off.


  Arguments:
     None

  Returns:
     A value that can be assigned to mFvInstance->FlashOffset
     as the location we may right, otherwise 0.
--*/
{
  UINT32 total_data;
  UINT32 device_size;
  UINT32 VolumeStart;
  UINT8 buffer[32];

  device_size = ReadDeviceId ();
  // newer write location 00051100

  for (total_data = 0; total_data < device_size; ) {
    UINT32 len;
    if ((device_size - total_data >= 24) && (ReadSpi (total_data, buffer, 24) == 24)) {
      len = 0;
      len += (*(UINT8 *)&buffer[5]) << 16;
      len += (*(UINT8 *)&buffer[6]) << 8;
      len += (*(UINT8 *)&buffer[7]);

      // round up to nearest 8 byte align
      len += 7;
      len &= ~7U;

      buffer[24]=0;
      DEBUG ((DEBUG_INFO, "%X len=%d filename=%a \n", *(UINT32 *)buffer,
              len, (char *)&buffer[8]));
      if (*(UINT32 *)buffer == 0xFFFFFFFF) {
        break;
      }
      if (len + 8 > device_size - total_data) {
        return 0;
      }

      total_data += 8 + len;
    } else {
      DEBUG ((DEBUG_ERROR, "Didn't get correct amount of data from SPI, abort its use\n"));
      return 0;
    }
  }

  DEBUG ((DEBUG_INFO, "First free sector at %X free space remaining %dK \n", total_data,(device_size-total_data)/1024));
  if ((device_size - total_data) > SIZE_128KB) {
    // Keep the legacy placement when the entire FV fits after the record chain.
    VolumeStart = (total_data + SIZE_4KB) & 0xFFFFE000;
    if ((VolumeStart > total_data) && (VolumeStart <= device_size - SIZE_128KB)) {
      DEBUG ((DEBUG_INFO, "Start of Fv at %X\n", VolumeStart));
      return VolumeStart;
    }
  }

  return 0;
}


STATIC
INT32
FlashRead (
    UINT32 Addr,
    UINT8 *Buffer,
    UINT32 Len)
/*++

  Routine Description:
     Reads Len data from variable storage area into Buffer

  Arguments:
     Addr    -  Offset into variable store region
     Buffer  -  Buffer where data is returned, this
                buffer must be at least 5 bytes long to
                hold the command.
     Len     -  Number of bytes to read into Buffer

  Returns:
     Number of bytes read
--*/
{
  return ReadSpi (mFvInstance->FlashOffset + Addr, Buffer, Len);
}
#endif

STATIC
EFI_STATUS
WaitForSpiStatus (
  IN UINT8  Mask,
  IN UINT8  Value,
  IN UINT32 TimeoutUs
  )
{
  UINT8 Buffer[1];
  UINT64 Start;
  UINT64 TimeoutTicks;

  TimeoutTicks = DivU64x32 (
                   MultU64x32 (GetPerformanceCounterProperties (NULL, NULL), TimeoutUs),
                   1000000
                   );
  Start = GetPerformanceCounter ();
  do {
    Buffer[0] = 0x05; // Read status register.
    if (DoSpiCommand (Buffer, 1, 1) != 1) {
      return EFI_DEVICE_ERROR;
    }

    if ((Buffer[0] & Mask) == Value) {
      return EFI_SUCCESS;
    }

  } while ((GetPerformanceCounter () - Start) < TimeoutTicks);

  DEBUG ((DEBUG_ERROR, "SPI flash status timeout (mask %02x, expected %02x)\n", Mask, Value));
  return EFI_DEVICE_ERROR;
}


STATIC
EFI_STATUS
ModifySpi (
  IN OUT UINT8 *Command,
  IN     UINTN CommandSize,
  IN     UINT32 TimeoutUs
  )
{
  EFI_STATUS Status;
  UINT8 WriteEnable = 0x06;

  // A previous command may still be busy after a timeout.
  Status = WaitForSpiStatus (SPI_FLASH_STATUS_BUSY, 0, SPI_FLASH_ERASE_TIMEOUT_US);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (DoSpiCommand (&WriteEnable, 0, 1) != 0) {
    return EFI_DEVICE_ERROR;
  }

  Status = WaitForSpiStatus (SPI_FLASH_STATUS_BUSY | SPI_FLASH_STATUS_WEL,
                            SPI_FLASH_STATUS_WEL, SPI_FLASH_PROGRAM_TIMEOUT_US);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (DoSpiCommand (Command, 0, CommandSize) != 0) {
    return EFI_DEVICE_ERROR;
  }

  return WaitForSpiStatus (SPI_FLASH_STATUS_BUSY | SPI_FLASH_STATUS_WEL, 0, TimeoutUs);
}


//
// Program and verify each page fragment. Return the verified byte count even
// when a later fragment fails.
//
STATIC
EFI_STATUS
ProgramSpi (
  IN     UINT32      FlashAddress,
  IN     CONST UINT8 *Buffer,
  IN OUT UINTN       *NumBytes
  )
{
  EFI_STATUS Status;
  UINTN Length;
  UINTN PageBytes;
  UINT8 Command[4 + SPI_FLASH_PAGE_SIZE];

  Length = *NumBytes;
  *NumBytes = 0;

  while (*NumBytes < Length) {
    PageBytes = MIN (Length - *NumBytes, SPI_FLASH_PAGE_SIZE - (FlashAddress % SPI_FLASH_PAGE_SIZE));
    Command[0] = 0x02; // Page program.
    Command[1] = (UINT8)(FlashAddress >> 16);
    Command[2] = (UINT8)(FlashAddress >> 8);
    Command[3] = (UINT8)FlashAddress;
    CopyMem (&Command[4], Buffer + *NumBytes, PageBytes);

    Status = ModifySpi (Command, 4 + PageBytes, SPI_FLASH_PROGRAM_TIMEOUT_US);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    if ((ReadSpi (FlashAddress, Command, PageBytes) != (INT32)PageBytes) ||
        (CompareMem (Command, Buffer + *NumBytes, PageBytes) != 0)) {
      DEBUG ((DEBUG_ERROR, "SPI flash program verification failed at %x\n", FlashAddress));
      return EFI_DEVICE_ERROR;
    }

    FlashAddress += PageBytes;
    *NumBytes += PageBytes;
  }

  return EFI_SUCCESS;
}


STATIC
EFI_STATUS
EraseSpi (
  IN     UINT32 FlashAddress,
  IN OUT UINTN *NumBytes
  )
{
  EFI_STATUS Status;
  UINTN Length;
  UINTN Offset;
  UINTN Index;
  UINT8 Buffer[SPI_FLASH_PAGE_SIZE];

  Length = *NumBytes;
  *NumBytes = 0;
  if (((FlashAddress % SPI_FLASH_SECTOR_SIZE) != 0) ||
      ((Length % SPI_FLASH_SECTOR_SIZE) != 0)) {
    return EFI_INVALID_PARAMETER;
  }

  while (*NumBytes < Length) {
    Buffer[0] = 0x20; // Sector erase.
    Buffer[1] = (UINT8)(FlashAddress >> 16);
    Buffer[2] = (UINT8)(FlashAddress >> 8);
    Buffer[3] = (UINT8)FlashAddress;
    Status = ModifySpi (Buffer, 4, SPI_FLASH_ERASE_TIMEOUT_US);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    for (Offset = 0; Offset < SPI_FLASH_SECTOR_SIZE; Offset += sizeof (Buffer)) {
      if (ReadSpi (FlashAddress + Offset, Buffer, sizeof (Buffer)) != sizeof (Buffer)) {
        return EFI_DEVICE_ERROR;
      }

      for (Index = 0; Index < sizeof (Buffer); Index++) {
        if (Buffer[Index] != 0xff) {
          DEBUG ((DEBUG_ERROR, "SPI flash erase verification failed at %x\n", FlashAddress));
          return EFI_DEVICE_ERROR;
        }
      }
    }

    FlashAddress += SPI_FLASH_SECTOR_SIZE;
    *NumBytes += SPI_FLASH_SECTOR_SIZE;
  }

  return EFI_SUCCESS;
}



#if (RPI_MODEL == 4) && SPI_VARIABLES
STATIC BOOLEAN mBootFlashLocked;
STATIC RASPBERRY_PI_BOOT_FLASH_PROTOCOL mBootFlash;

STATIC
VOID
EFIAPI
LockBootFlash (
  IN EFI_EVENT Event,
  IN VOID      *Context
  )
{
  mBootFlashLocked = TRUE;
  gBS->CloseEvent (Event);
}

#define BOOT_RECORD_MAGIC       0x55AAF00F
#define BOOT_RECORD_MAGIC_MASK  0xFFFFF00F
#define BOOT_RECORD_PADDING     0x55AAFEEF
#define BOOT_RECORD_FILE        0x55AAF11F
#define BOOT_RECORD_CHECKSUM    0x55AAF33F
#define BOOT_RECORD_LZ4         0x55AAF44F

typedef struct {
  CONST UINT8 *Data;
  UINTN        Length;
} BOOT_FLASH_RECORD;

STATIC
EFI_STATUS
ScanBootFlashRecords (
  IN  CONST UINT8         *Image,
  IN  UINTN               ImageSize,
  IN  BOOLEAN             Stock,
  OUT BOOT_FLASH_RECORD   *Hub,
  OUT BOOT_FLASH_RECORD   *Mcu
  )
{
  UINTN Offset;
  UINT32 Magic;
  UINTN Size;
  BOOT_FLASH_RECORD *Record;
  BOOLEAN HasBootMain;
  BOOLEAN HasBootConfig;

  HasBootMain = FALSE;
  HasBootConfig = FALSE;
  ZeroMem (Hub, sizeof (*Hub));
  ZeroMem (Mcu, sizeof (*Mcu));

  for (Offset = 0; ImageSize - Offset >= 8; Offset += 8 + Size) {
    Magic = SwapBytes32 (ReadUnaligned32 ((CONST UINT32 *)(Image + Offset)));
    Size = SwapBytes32 (ReadUnaligned32 ((CONST UINT32 *)(Image + Offset + 4)));
    if (Stock && (Magic == MAX_UINT32) && (Size == MAX_UINT32)) {
      return ((Offset != RPI_BOOT_FLASH_RECORD_SIZE) && HasBootMain && HasBootConfig &&
              (Hub->Data != NULL) && (Mcu->Data != NULL)) ? EFI_SUCCESS : EFI_COMPROMISED_DATA;
    }

    if (((Magic & BOOT_RECORD_MAGIC_MASK) != BOOT_RECORD_MAGIC) ||
        ((Offset == 0) != (Magic == BOOT_RECORD_MAGIC)) ||
        (Size == 0) || (Size > ImageSize - Offset - 8)) {
      return EFI_COMPROMISED_DATA;
    }

    Record = NULL;
    if ((Size >= 16) &&
        ((Magic == BOOT_RECORD_FILE) || (Magic == BOOT_RECORD_CHECKSUM) ||
         (Magic == BOOT_RECORD_LZ4))) {
      if (CompareMem (Image + Offset + 8, "vl805hub.bin", 12) == 0) {
        Record = Hub;
      } else if (CompareMem (Image + Offset + 8, "vl805mcu.bin", 12) == 0) {
        Record = Mcu;
      } else if (CompareMem (Image + Offset + 8, "bootmain", sizeof ("bootmain")) == 0) {
        HasBootMain = TRUE;
      } else if (CompareMem (Image + Offset + 8, "bootconf.txt", 12) == 0) {
        HasBootConfig = TRUE;
      }
    }

    Size = ALIGN_VALUE (Size, 8);
    if (Size > ImageSize - Offset - 8) {
      return EFI_COMPROMISED_DATA;
    }

    if (Record != NULL) {
      if (Record->Data != NULL) {
        return EFI_COMPROMISED_DATA;
      }

      Record->Data = Image + Offset;
      Record->Length = 8 + Size;
    }
  }

  return (!Stock && (Offset == ImageSize)) ? EFI_SUCCESS : EFI_COMPROMISED_DATA;
}


STATIC
BOOLEAN
CanMigrateBootFlash (
  VOID
  )
{
  UINT8             *Image;
  BOOT_FLASH_RECORD Hub;
  BOOT_FLASH_RECORD Mcu;
  BOOLEAN           Supported;

  Image = AllocatePool (RPI_BOOT_FLASH_RESERVED_OFFSET);
  if (Image == NULL) {
    return FALSE;
  }

  GpioPinFuncSet (40, GPIO_FSEL_ALT4);
  GpioPinFuncSet (41, GPIO_FSEL_ALT4);
  Supported = (ReadDeviceId () == RPI_BOOT_FLASH_IMAGE_SIZE) &&
              (ReadSpi (0, Image, RPI_BOOT_FLASH_RESERVED_OFFSET) == RPI_BOOT_FLASH_RESERVED_OFFSET) &&
              !EFI_ERROR (ScanBootFlashRecords (Image, RPI_BOOT_FLASH_RESERVED_OFFSET, TRUE, &Hub, &Mcu));
  GpioPinFuncSet (40, GPIO_FSEL_ALT0);
  GpioPinFuncSet (41, GPIO_FSEL_ALT0);
  FreePool (Image);
  return Supported;
}


STATIC
EFI_STATUS
EFIAPI
ValidateBootFlashImage (
  IN CONST UINT8 *Image,
  IN UINTN       ImageSize
  )
{
  EFI_STATUS Status;
  BOOT_FLASH_RECORD Hub;
  BOOT_FLASH_RECORD Mcu;

  if ((Image == NULL) || (ImageSize < 16) ||
      (ImageSize >= RPI_BOOT_FLASH_RECORD_SIZE) || ((ImageSize % 8) != 0)) {
    return EFI_INVALID_PARAMETER;
  }

  if (mBootFlashLocked) {
    return EFI_ACCESS_DENIED;
  }

  if ((mFvInstance->FvLength != SIZE_128KB) ||
      (mFvInstance->FlashOffset != (mBootFlash.Migration ? 0 : RPI_BOOT_FLASH_VAR_OFFSET))) {
    return EFI_UNSUPPORTED;
  }

  Status = ScanBootFlashRecords (Image, ImageSize, FALSE, &Hub, &Mcu);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  // The two installed VL805 records are copied into the new image verbatim.
  return ((Hub.Data == NULL) && (Mcu.Data == NULL)) ? EFI_SUCCESS : EFI_COMPROMISED_DATA;
}


STATIC
EFI_STATUS
ReplaceBootFlashSector (
  IN UINT32      Offset,
  IN CONST UINT8 *Data
  )
{
  UINTN Length;
  UINTN Index;
  EFI_STATUS Status;

  Length = SPI_FLASH_SECTOR_SIZE;
  Status = EraseSpi (Offset, &Length);
  if (!EFI_ERROR (Status)) {
    for (Index = 0; (Index < Length) && (Data[Index] == MAX_UINT8); Index++) {
    }

    if (Index != Length) {
      Status = ProgramSpi (Offset, Data, &Length);
    }
  }

  return Status;
}


//
// Update the resident record chain. A stock migration also installs the
// erased end marker and moves the running variable volume into the new layout.
//
STATIC
EFI_STATUS
EFIAPI
UpdateBootFlash (
  IN CONST UINT8 *Image,
  IN UINTN       ImageSize
  )
{
  EFI_STATUS Status;
  UINT8 *Original;
  UINT8 *Packed;
  UINTN Offset;
  UINTN RestoreOffset;
  UINTN Padding;
  UINTN ChangedSectors;
  UINTN FlashSize;
  UINTN BootSize;
  UINTN Position;
  BOOLEAN Touched[RPI_BOOT_FLASH_RESERVED_OFFSET / SPI_FLASH_SECTOR_SIZE];
  BOOT_FLASH_RECORD Hub;
  BOOT_FLASH_RECORD Mcu;

  Status = ValidateBootFlashImage (Image, ImageSize);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  FlashSize = mBootFlash.Migration ? RPI_BOOT_FLASH_RESERVED_OFFSET : RPI_BOOT_FLASH_RECORD_SIZE;
  BootSize = mBootFlash.Migration ? RPI_BOOT_FLASH_VAR_OFFSET : FlashSize;
  Original = AllocatePool (2 * FlashSize);
  if (Original == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Packed = Original + FlashSize;

  GpioPinFuncSet (40, GPIO_FSEL_ALT4);
  GpioPinFuncSet (41, GPIO_FSEL_ALT4);

  if (ReadDeviceId () != RPI_BOOT_FLASH_IMAGE_SIZE) {
    Status = EFI_UNSUPPORTED;
    goto Done;
  }

  if (ReadSpi (0, Original, FlashSize) != (INT32)FlashSize) {
    Status = EFI_DEVICE_ERROR;
    goto Done;
  }

  Status = ScanBootFlashRecords (Original, FlashSize, mBootFlash.Migration, &Hub, &Mcu);
  if (EFI_ERROR (Status) || (Hub.Data == NULL) || (Mcu.Data == NULL)) {
    Status = EFI_COMPROMISED_DATA;
    goto Done;
  }

  Padding = RPI_BOOT_FLASH_RECORD_SIZE - ImageSize;
  if (Hub.Length + Mcu.Length + 16 > Padding) {
    Status = EFI_BAD_BUFFER_SIZE;
    goto Done;
  }

  CopyMem (Packed, Image, ImageSize);
  CopyMem (Packed + ImageSize, Hub.Data, Hub.Length);
  CopyMem (Packed + ImageSize + Hub.Length, Mcu.Data, Mcu.Length);
  Offset = ImageSize + Hub.Length + Mcu.Length;
  Padding = RPI_BOOT_FLASH_RECORD_SIZE - Offset;
  WriteUnaligned32 ((UINT32 *)(Packed + Offset), SwapBytes32 (BOOT_RECORD_PADDING));
  WriteUnaligned32 ((UINT32 *)(Packed + Offset + 4), SwapBytes32 ((UINT32)(Padding - 8)));
  SetMem (Packed + Offset + 8, Padding - 8, 0xff);

  if (mBootFlash.Migration) {
    SetMem (Packed + RPI_BOOT_FLASH_RECORD_SIZE, FlashSize - RPI_BOOT_FLASH_RECORD_SIZE, MAX_UINT8);
    CopyMem (Packed + RPI_BOOT_FLASH_VAR_OFFSET, mFvInstance->VolumeHeader, mFvInstance->FvLength);
  }

  //
  // Finish the boot chain and end marker before reclaiming the old tail.
  // Write each range in reverse order, so its header is committed last.
  //
  ZeroMem (Touched, sizeof (Touched));
  ChangedSectors = 0;
  for (Position = 0; Position < FlashSize; Position += SPI_FLASH_SECTOR_SIZE) {
    Offset = (Position < BootSize) ? BootSize - Position : FlashSize - (Position - BootSize);
    Offset -= SPI_FLASH_SECTOR_SIZE;
    if (CompareMem (Original + Offset, Packed + Offset, SPI_FLASH_SECTOR_SIZE) == 0) {
      continue;
    }

    Touched[Offset / SPI_FLASH_SECTOR_SIZE] = TRUE;
    Status = ReplaceBootFlashSector (Offset, Packed + Offset);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "Boot EEPROM update failed at %x: %r\n", (UINT32)Offset, Status));
      break;
    }

    ChangedSectors++;
  }

  if (EFI_ERROR (Status)) {
    for (RestoreOffset = FlashSize; RestoreOffset != 0;) {
      RestoreOffset -= SPI_FLASH_SECTOR_SIZE;
      if (Touched[RestoreOffset / SPI_FLASH_SECTOR_SIZE] &&
          EFI_ERROR (ReplaceBootFlashSector (RestoreOffset, Original + RestoreOffset))) {
        DEBUG ((DEBUG_ERROR, "Boot EEPROM rollback failed at %x\n", (UINT32)RestoreOffset));
        Status = EFI_ABORTED;
      }
    }
  } else {
    if (mBootFlash.Migration) {
      // Subsequent FMP status writes must go to the migrated variable store.
      mFvInstance->FlashOffset = RPI_BOOT_FLASH_VAR_OFFSET;
      mFvInstance->Dirty = FALSE;
    }

    mBootFlash.UpdateApplied = TRUE;
    DEBUG ((DEBUG_INFO, "Boot EEPROM update verified %u changed sectors\n", (UINT32)ChangedSectors));
  }

Done:
  GpioPinFuncSet (40, GPIO_FSEL_ALT0);
  GpioPinFuncSet (41, GPIO_FSEL_ALT0);
  FreePool (Original);
  return Status;
}

STATIC RASPBERRY_PI_BOOT_FLASH_PROTOCOL mBootFlash = {
  ValidateBootFlashImage,
  UpdateBootFlash,
  !RESIDENT_VPU,
  FALSE
};
#endif

EFI_STATUS
VarStoreWrite (
  IN     UINTN Address,
  IN OUT UINTN *NumBytes,
  IN     UINT8 *Buffer
  )
{
  EFI_STATUS Status;

  if ((Address < mFvInstance->FvBase) ||
      (Address - mFvInstance->FvBase > mFvInstance->FvLength) ||
      (*NumBytes > mFvInstance->FvLength - (Address - mFvInstance->FvBase))) {
    return EFI_INVALID_PARAMETER;
  }

  Status = EFI_SUCCESS;
  if (mFvInstance->FlashOffset) {
    GpioPinFuncSet (40, GPIO_FSEL_ALT4);
    GpioPinFuncSet (41, GPIO_FSEL_ALT4);

    Status = ProgramSpi (mFvInstance->FlashOffset + Address - mFvInstance->FvBase, Buffer, NumBytes);

    GpioPinFuncSet (40, GPIO_FSEL_ALT0);
    GpioPinFuncSet (41, GPIO_FSEL_ALT0);
  } else {
    mFvInstance->Dirty = TRUE;
  }

  CopyMem ((VOID *)Address, Buffer, *NumBytes);
  return Status;
}


EFI_STATUS
VarStoreErase (
  IN UINTN Address,
  IN UINTN LbaLength
  )
{
  EFI_STATUS Status;

  if ((Address < mFvInstance->FvBase) ||
      (Address - mFvInstance->FvBase > mFvInstance->FvLength) ||
      (LbaLength > mFvInstance->FvLength - (Address - mFvInstance->FvBase))) {
    return EFI_INVALID_PARAMETER;
  }

  Status = EFI_SUCCESS;
  if (mFvInstance->FlashOffset) {
    GpioPinFuncSet (40, GPIO_FSEL_ALT4);
    GpioPinFuncSet (41, GPIO_FSEL_ALT4);

    Status = EraseSpi (mFvInstance->FlashOffset + Address - mFvInstance->FvBase, &LbaLength);

    GpioPinFuncSet (40, GPIO_FSEL_ALT0);
    GpioPinFuncSet (41, GPIO_FSEL_ALT0);
  } else {
    mFvInstance->Dirty = TRUE;
  }

  SetMem ((VOID *)Address, LbaLength, 0xff);
  return Status;
}


EFI_STATUS
FvbGetVolumeAttributes (
  OUT EFI_FVB_ATTRIBUTES_2 *Attributes
  )
{
  *Attributes = mFvInstance->VolumeHeader->Attributes;
  return EFI_SUCCESS;
}


EFI_STATUS
FvbGetLbaAddress (
  IN  EFI_LBA Lba,
  OUT UINTN *LbaAddress,
  OUT UINTN *LbaLength,
  OUT UINTN *NumOfBlocks
  )
/*++

  Routine Description:
    Retrieves the starting address of an LBA in an FV

  Arguments:
    Lba                   - The logical block address
    LbaAddress            - On output, contains the physical starting address
                            of the Lba
    LbaLength             - On output, contains the length of the block
    NumOfBlocks           - A pointer to a caller allocated UINTN in which the
                            number of consecutive blocks starting with Lba is
                            returned. All blocks in this range have a size of
                            BlockSize

  Returns:
    EFI_SUCCESS
    EFI_INVALID_PARAMETER

--*/
{

  UINT32 NumBlocks;
  UINT32 BlockLength;
  UINTN Offset;
  EFI_LBA StartLba;
  EFI_LBA NextLba;
  EFI_FV_BLOCK_MAP_ENTRY *BlockMap;

  StartLba = 0;
  Offset = 0;
  BlockMap = &(mFvInstance->VolumeHeader->BlockMap[0]);

  //
  // Parse the blockmap of the FV to find which map entry the Lba belongs to.
  //
  while (TRUE) {
    if (BlockMap->NumBlocks==0xFFFFFFFF) {
      NumBlocks = mFvInstance->NumOfBlocks;
    } else {
      NumBlocks = BlockMap->NumBlocks;
    }
    if (BlockMap->Length==0xFFFFFFFF) {
      BlockLength = mFvInstance->BlockSize;
    } else {
      BlockLength = BlockMap->Length;
    }

    if (NumBlocks == 0 || BlockLength == 0) {
      return EFI_INVALID_PARAMETER;
    }

    NextLba = StartLba + NumBlocks;

    //
    // The map entry found.
    //
    if (Lba >= StartLba && Lba < NextLba) {
      Offset = Offset + (UINTN)MultU64x32 ((Lba - StartLba), BlockLength);
      if (LbaAddress != NULL) {
        *LbaAddress = mFvInstance->FvBase + Offset;
      }

      if (LbaLength != NULL) {
        *LbaLength = BlockLength;
      }

      if (NumOfBlocks != NULL) {
        *NumOfBlocks = (UINTN)(NextLba - Lba);
      }

      return EFI_SUCCESS;
    }

    StartLba = NextLba;
    Offset = Offset + NumBlocks * BlockLength;
    BlockMap++;
  }

}


EFI_STATUS
FvbEraseBlock (
  IN EFI_LBA Lba
  )
/*++

Routine Description:
  Erases and initializes a firmware volume block

Arguments:
  Lba                   - The logical block index to be erased

Returns:
  EFI_SUCCESS           - The erase request was successfully completed
  EFI_ACCESS_DENIED     - The firmware volume is in the WriteDisabled state
  EFI_DEVICE_ERROR      - The block device is not functioning correctly and
                          could not be written. Firmware device may have been
                          partially erased
  EFI_INVALID_PARAMETER

--*/
{
  EFI_FVB_ATTRIBUTES_2 Attributes;
  UINTN                LbaAddress;
  UINTN                LbaLength;
  EFI_STATUS           Status;

  //
  // Check if the FV is write enabled
  //
  FvbGetVolumeAttributes (&Attributes);

  if ((Attributes & EFI_FVB2_WRITE_STATUS) == 0) {
    return EFI_ACCESS_DENIED;
  }
  //
  // Get the starting address of the block for erase. For debug reasons,
  // LbaWriteAddress may not be the same as LbaAddress.
  //
  Status = FvbGetLbaAddress (Lba, &LbaAddress, &LbaLength, NULL);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  return VarStoreErase (
           LbaAddress,
           LbaLength
         );
}


EFI_STATUS
FvbSetVolumeAttributes (
  IN OUT EFI_FVB_ATTRIBUTES_2 *Attributes
  )
/*++

  Routine Description:
    Modifies the current settings of the firmware volume according to the
    input parameter, and returns the new setting of the volume

  Arguments:
    Attributes            - On input, it is a pointer to EFI_FVB_ATTRIBUTES_2
                            containing the desired firmware volume settings.
                            On successful return, it contains the new setting.

  Returns:
    EFI_SUCCESS           - Successfully returns
    EFI_ACCESS_DENIED     - The volume setting is locked and cannot be modified
    EFI_INVALID_PARAMETER

--*/
{
  EFI_FVB_ATTRIBUTES_2 OldAttributes;
  EFI_FVB_ATTRIBUTES_2 *AttribPtr;
  UINT32 Capabilities;
  UINT32 OldStatus;
  UINT32 NewStatus;
  EFI_FVB_ATTRIBUTES_2 UnchangedAttributes;

  AttribPtr =
    (EFI_FVB_ATTRIBUTES_2*) &(mFvInstance->VolumeHeader->Attributes);
  OldAttributes = *AttribPtr;
  Capabilities = OldAttributes & (EFI_FVB2_READ_DISABLED_CAP | \
                                  EFI_FVB2_READ_ENABLED_CAP |    \
                                  EFI_FVB2_WRITE_DISABLED_CAP |  \
                                  EFI_FVB2_WRITE_ENABLED_CAP |   \
                                  EFI_FVB2_LOCK_CAP              \
                                  );
  OldStatus = OldAttributes & EFI_FVB2_STATUS;
  NewStatus = *Attributes & EFI_FVB2_STATUS;

  UnchangedAttributes = EFI_FVB2_READ_DISABLED_CAP  | \
                        EFI_FVB2_READ_ENABLED_CAP   | \
                        EFI_FVB2_WRITE_DISABLED_CAP | \
                        EFI_FVB2_WRITE_ENABLED_CAP  | \
                        EFI_FVB2_LOCK_CAP           | \
                        EFI_FVB2_STICKY_WRITE       | \
                        EFI_FVB2_MEMORY_MAPPED      | \
                        EFI_FVB2_ERASE_POLARITY     | \
                        EFI_FVB2_READ_LOCK_CAP      | \
                        EFI_FVB2_WRITE_LOCK_CAP     | \
                        EFI_FVB2_ALIGNMENT;

  //
  // Some attributes of FV is read only can *not* be set.
  //
  if ((OldAttributes & UnchangedAttributes) ^ (*Attributes & UnchangedAttributes)) {
    return EFI_INVALID_PARAMETER;
  }

  //
  // If firmware volume is locked, no status bit can be updated.
  //
  if (OldAttributes & EFI_FVB2_LOCK_STATUS) {
    if (OldStatus ^ NewStatus) {
      return EFI_ACCESS_DENIED;
    }
  }

  //
  // Test read disable.
  //
  if ((Capabilities & EFI_FVB2_READ_DISABLED_CAP) == 0) {
    if ((NewStatus & EFI_FVB2_READ_STATUS) == 0) {
      return EFI_INVALID_PARAMETER;
    }
  }

  //
  // Test read enable.
  //
  if ((Capabilities & EFI_FVB2_READ_ENABLED_CAP) == 0) {
    if (NewStatus & EFI_FVB2_READ_STATUS) {
      return EFI_INVALID_PARAMETER;
    }
  }

  //
  // Test write disable.
  //
  if ((Capabilities & EFI_FVB2_WRITE_DISABLED_CAP) == 0) {
    if ((NewStatus & EFI_FVB2_WRITE_STATUS) == 0) {
      return EFI_INVALID_PARAMETER;
    }
  }

  //
  // Test write enable.
  //
  if ((Capabilities & EFI_FVB2_WRITE_ENABLED_CAP) == 0) {
    if (NewStatus & EFI_FVB2_WRITE_STATUS) {
      return EFI_INVALID_PARAMETER;
    }
  }

  //
  // Test lock.
  //
  if ((Capabilities & EFI_FVB2_LOCK_CAP) == 0) {
    if (NewStatus & EFI_FVB2_LOCK_STATUS) {
      return EFI_INVALID_PARAMETER;
    }
  }

  *AttribPtr = (*AttribPtr) & (0xFFFFFFFF & (~EFI_FVB2_STATUS));
  *AttribPtr = (*AttribPtr) | NewStatus;

  if (mFvInstance->FlashOffset) {
    EFI_STATUS Status;
    UINTN Length = SIZE_4KB;

    GpioPinFuncSet (40, GPIO_FSEL_ALT4);
    GpioPinFuncSet (41, GPIO_FSEL_ALT4);

    Status = EraseSpi (mFvInstance->FlashOffset, &Length);
    if (!EFI_ERROR (Status)) {
      Status = ProgramSpi (mFvInstance->FlashOffset, (UINT8 *)mFvInstance->VolumeHeader, &Length);
    }

    GpioPinFuncSet (40, GPIO_FSEL_ALT0);
    GpioPinFuncSet (41, GPIO_FSEL_ALT0);

    if (EFI_ERROR (Status)) {
      *AttribPtr = OldAttributes;
      return Status;
    }
  }

  *Attributes = *AttribPtr;
  return EFI_SUCCESS;
}


EFI_STATUS
EFIAPI
FvbProtocolGetPhysicalAddress (
  IN CONST EFI_FIRMWARE_VOLUME_BLOCK_PROTOCOL *This,
  OUT EFI_PHYSICAL_ADDRESS *Address
  )
{
  *Address = mFvInstance->FvBase;
  return EFI_SUCCESS;
}


EFI_STATUS
EFIAPI
FvbProtocolGetBlockSize (
  IN CONST EFI_FIRMWARE_VOLUME_BLOCK_PROTOCOL *This,
  IN CONST EFI_LBA Lba,
  OUT UINTN *BlockSize,
  OUT UINTN *NumOfBlocks
  )
/*++

  Routine Description:
    Retrieve the size of a logical block

  Arguments:
    This                  - Calling context
    Lba                   - Indicates which block to return the size for.
    BlockSize             - A pointer to a caller allocated UINTN in which
                            the size of the block is returned
    NumOfBlocks           - a pointer to a caller allocated UINTN in which the
                            number of consecutive blocks starting with Lba is
                            returned. All blocks in this range have a size of
                            BlockSize

  Returns:
    EFI_SUCCESS           - The firmware volume was read successfully and
                            contents are in Buffer

--*/
{
  EFI_STATUS Status;

  Status = FvbGetLbaAddress (
      Lba,
      NULL,
      BlockSize,
      NumOfBlocks
      );

  return Status;
}


EFI_STATUS
EFIAPI
FvbProtocolGetAttributes (
  IN CONST EFI_FIRMWARE_VOLUME_BLOCK_PROTOCOL *This,
  OUT EFI_FVB_ATTRIBUTES_2 *Attributes
  )
/*++

  Routine Description:
      Retrieves Volume attributes.  No polarity translations are done.

  Arguments:
      This                - Calling context
      Attributes          - output buffer which contains attributes

  Returns:
    EFI_SUCCESS           - Successfully returns

--*/
{
  return FvbGetVolumeAttributes (Attributes);
}


EFI_STATUS
EFIAPI
FvbProtocolSetAttributes (
  IN CONST EFI_FIRMWARE_VOLUME_BLOCK_PROTOCOL *This,
  IN OUT EFI_FVB_ATTRIBUTES_2 *Attributes
  )
/*++

  Routine Description:
    Sets Volume attributes. No polarity translations are done.

  Arguments:
    This                  - Calling context
    Attributes            - output buffer which contains attributes

  Returns:
    EFI_SUCCESS           - Successfully returns

--*/
{
  return FvbSetVolumeAttributes (Attributes);
}


EFI_STATUS
EFIAPI
FvbProtocolEraseBlocks (
  IN CONST EFI_FIRMWARE_VOLUME_BLOCK_PROTOCOL*This,
  ...
  )
/*++

  Routine Description:

    The EraseBlock() function erases one or more blocks as denoted by the
    variable argument list. The entire parameter list of blocks must be
    verified prior to erasing any blocks.  If a block is requested that does
    not exist within the associated firmware volume (it has a larger index than
    the last block of the firmware volume), the EraseBlock() function must
    return EFI_INVALID_PARAMETER without modifying the contents of the firmware
    volume.

  Arguments:
    This                  - Calling context
    ...                   - Starting LBA followed by Number of Lba to erase.
                            a -1 to terminate the list.

  Returns:
    EFI_SUCCESS           - The erase request was successfully completed
    EFI_ACCESS_DENIED     - The firmware volume is in the WriteDisabled state
    EFI_DEVICE_ERROR      - The block device is not functioning correctly and
                            could not be written. Firmware device may have been
                            partially erased

--*/
{
  UINTN NumOfBlocks;
  VA_LIST args;
  EFI_LBA StartingLba;
  UINTN NumOfLba;
  EFI_STATUS Status;

  NumOfBlocks = mFvInstance->NumOfBlocks;
  VA_START (args, This);

  do {
    StartingLba = VA_ARG (args, EFI_LBA);
    if (StartingLba == EFI_LBA_LIST_TERMINATOR) {
      break;
    }

    NumOfLba = VA_ARG (args, UINTN);

    if ((NumOfLba == 0) || ((StartingLba + NumOfLba) > NumOfBlocks)) {
      VA_END (args);
      return EFI_INVALID_PARAMETER;
    }
  } while (1);

  VA_END (args);

  VA_START (args, This);
  do {
    StartingLba = VA_ARG (args, EFI_LBA);
    if (StartingLba == EFI_LBA_LIST_TERMINATOR) {
      break;
    }

    NumOfLba = VA_ARG (args, UINTN);

    while (NumOfLba > 0) {
      Status = FvbEraseBlock (StartingLba);
      if (EFI_ERROR (Status)) {
        VA_END (args);
        return Status;
      }

      StartingLba++;
      NumOfLba--;
    }

  } while (1);

  VA_END (args);

  return EFI_SUCCESS;
}


EFI_STATUS
EFIAPI
FvbProtocolWrite (
  IN CONST EFI_FIRMWARE_VOLUME_BLOCK_PROTOCOL *This,
  IN       EFI_LBA Lba,
  IN       UINTN Offset,
  IN OUT   UINTN *NumBytes,
  IN       UINT8 *Buffer
  )
/*++

  Routine Description:

    Writes data beginning at Lba:Offset from FV. The write terminates either
    when *NumBytes of data have been written, or when a block boundary is
    reached.  *NumBytes is updated to reflect the actual number of bytes
    written. The write opertion does not include erase. This routine will
    attempt to write only the specified bytes. If the writes do not stick,
    it will return an error.

  Arguments:
    This                  - Calling context
    Lba                   - Block in which to begin write
    Offset                - Offset in the block at which to begin write
    NumBytes              - On input, indicates the requested write size. On
                            output, indicates the actual number of bytes
                            written
    Buffer                - Buffer containing source data for the write.

  Returns:
    EFI_SUCCESS           - The firmware volume was written successfully
    EFI_BAD_BUFFER_SIZE   - Write attempted across a LBA boundary. On output,
                            NumBytes contains the total number of bytes
                            actually written
    EFI_ACCESS_DENIED     - The firmware volume is in the WriteDisabled state
    EFI_DEVICE_ERROR      - The block device is not functioning correctly and
                            could not be written
    EFI_INVALID_PARAMETER - NumBytes or Buffer are NULL

--*/
{
  EFI_FVB_ATTRIBUTES_2 Attributes;
  UINTN LbaAddress;
  UINTN LbaLength;
  EFI_STATUS Status = EFI_SUCCESS;
  EFI_STATUS ReturnStatus;

  //
  // Check for invalid conditions.
  //
  if ((NumBytes == NULL) || (Buffer == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  if (*NumBytes == 0) {
    return EFI_INVALID_PARAMETER;
  }

  Status = FvbGetLbaAddress (Lba, &LbaAddress, &LbaLength, NULL);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  //
  // Check if the FV is write enabled.
  //
  FvbGetVolumeAttributes (&Attributes);

  if ((Attributes & EFI_FVB2_WRITE_STATUS) == 0) {
    return EFI_ACCESS_DENIED;
  }

  //
  // Perform boundary checks and adjust NumBytes.
  //
  if (Offset > LbaLength) {
    return EFI_INVALID_PARAMETER;
  }

  // forces this write to split
  if (*NumBytes > LbaLength - Offset) {
    *NumBytes = (UINT32)(LbaLength - Offset);
    Status = EFI_BAD_BUFFER_SIZE;
  }

  ReturnStatus = VarStoreWrite (
                   LbaAddress + Offset,
                   NumBytes,
                   Buffer
                 );
  if (EFI_ERROR (ReturnStatus)) {
    return ReturnStatus;
  }

  return Status;
}


EFI_STATUS
EFIAPI
FvbProtocolRead (
  IN CONST EFI_FIRMWARE_VOLUME_BLOCK_PROTOCOL *This,
  IN CONST EFI_LBA Lba,
  IN CONST UINTN Offset,
  IN OUT UINTN *NumBytes,
  IN UINT8 *Buffer
  )
/*++

  Routine Description:

    Reads data beginning at Lba:Offset from FV. The Read terminates either
    when *NumBytes of data have been read, or when a block boundary is
    reached.  *NumBytes is updated to reflect the actual number of bytes
    written. The write opertion does not include erase. This routine will
    attempt to write only the specified bytes. If the writes do not stick,
    it will return an error.

  Arguments:
    This                  - Calling context
    Lba                   - Block in which to begin Read
    Offset                - Offset in the block at which to begin Read
    NumBytes              - On input, indicates the requested write size. On
                            output, indicates the actual number of bytes Read
    Buffer                - Buffer containing source data for the Read.

  Returns:
    EFI_SUCCESS           - The firmware volume was read successfully and
                            contents are in Buffer
    EFI_BAD_BUFFER_SIZE   - Read attempted across a LBA boundary. On output,
                            NumBytes contains the total number of bytes
                            returned in Buffer
    EFI_ACCESS_DENIED     - The firmware volume is in the ReadDisabled state
    EFI_DEVICE_ERROR      - The block device is not functioning correctly and
                            could not be read
    EFI_INVALID_PARAMETER - NumBytes or Buffer are NULL

--*/
{
  EFI_FVB_ATTRIBUTES_2 Attributes;
  UINTN LbaAddress;
  UINTN LbaLength;
  EFI_STATUS Status;

  //
  // Check for invalid conditions.
  //
  if ((NumBytes == NULL) || (Buffer == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  if (*NumBytes == 0) {
    return EFI_INVALID_PARAMETER;
  }

  Status = FvbGetLbaAddress (Lba, &LbaAddress, &LbaLength, NULL);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  //
  // Check if the FV is read enabled.
  //
  FvbGetVolumeAttributes (&Attributes);

  if ((Attributes & EFI_FVB2_READ_STATUS) == 0) {
    return EFI_ACCESS_DENIED;
  }

  //
  // Perform boundary checks and adjust NumBytes.
  //
  if (Offset > LbaLength) {
    return EFI_INVALID_PARAMETER;
  }

  if (LbaLength < (*NumBytes + Offset)) {
    *NumBytes = (UINT32)(LbaLength - Offset);
    Status = EFI_BAD_BUFFER_SIZE;
  }

  CopyMem (Buffer, (VOID*)(LbaAddress + Offset), (UINTN)*NumBytes);

  return Status;
}


EFI_STATUS
ValidateFvHeader (
  IN EFI_FIRMWARE_VOLUME_HEADER *FwVolHeader
  )
/*++

  Routine Description:
    Check the integrity of firmware volume header

  Arguments:
    FwVolHeader           - A pointer to a firmware volume header

  Returns:
    EFI_SUCCESS           - The firmware volume is consistent
    EFI_NOT_FOUND         - The firmware volume has corrupted. So it is not an
                            FV

--*/
{
  UINT16 Checksum;

  //
  // Verify the header revision, header signature, length
  // Length of FvBlock cannot be 2**64-1
  // HeaderLength cannot be an odd number.
  //
  if ((FwVolHeader->Revision != EFI_FVH_REVISION) ||
      (FwVolHeader->Signature != EFI_FVH_SIGNATURE) ||
      (FwVolHeader->FvLength == ((UINTN)-1)) ||
      (FwVolHeader->HeaderLength < sizeof (EFI_FIRMWARE_VOLUME_HEADER)) ||
      (FwVolHeader->HeaderLength > sizeof (EFI_FIRMWARE_VOLUME_HEADER) * 2) ||
      ((FwVolHeader->HeaderLength & 0x01) != 0)
      ) {
    return EFI_NOT_FOUND;
  }

  //
  // Verify the header checksum.
  //

  Checksum = CalculateSum16 ((UINT16*)FwVolHeader, FwVolHeader->HeaderLength);
  if (Checksum != 0) {
    return EFI_NOT_FOUND;
  }

  return EFI_SUCCESS;
}


extern EFI_EVENT VirtualAddressChangeEvent;

EFI_STATUS
EFIAPI
FvbUnload (
  IN EFI_HANDLE         ImageHandle
)
{
  gBS->CloseEvent (VirtualAddressChangeEvent);
  return EFI_SUCCESS;
}



EFI_STATUS
EFIAPI
FvbInitialize (
  IN EFI_HANDLE         ImageHandle,
  IN EFI_SYSTEM_TABLE   *SystemTable
  )
/*++

  Routine Description:
    This function does common initialization for FVB services

  Arguments:

  Returns:

--*/
{
  EFI_STATUS Status;
  UINT32 BufferSize;
  EFI_FV_BLOCK_MAP_ENTRY *PtrBlockMapEntry;
  EFI_FW_VOL_BLOCK_DEVICE *FvbDevice;
  UINT32 MaxLbaSize;
  EFI_PHYSICAL_ADDRESS BaseAddress;
  UINTN Length;
  UINTN NumOfBlocks;
  RETURN_STATUS PcdStatus;
  UINTN StartOffset;
  EFI_FIRMWARE_VOLUME_HEADER SpiBuffer[2];

  BaseAddress = PcdGet32 (PcdNvStorageVariableBase);
  Length = (FixedPcdGet32 (PcdFlashNvStorageVariableSize) +
    FixedPcdGet32 (PcdFlashNvStorageFtwWorkingSize) +
    FixedPcdGet32 (PcdFlashNvStorageFtwSpareSize) +
    FixedPcdGet32 (PcdNvStorageEventLogSize));
  StartOffset = BaseAddress - FixedPcdGet64 (PcdFdBaseAddress);


  BufferSize = sizeof (EFI_FW_VOL_INSTANCE);

  mFvInstance = AllocateRuntimeZeroPool (BufferSize);
  if (mFvInstance == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  mFvInstance->FvBase = (UINTN)BaseAddress;
  mFvInstance->FvLength = (UINTN)Length;
  mFvInstance->BlockSize = FixedPcdGet32 (PcdFirmwareBlockSize);
  mFvInstance->Offset = StartOffset;  // Start offset of RPI_EFI.FD file
  /*
   * Should I parse config.txt instead and find the real name?
   */
  mFvInstance->MappedFile = L"RPI_EFI.FD";
  /*
   * SPI Control
   */
  mFvInstance->SpiBase = BCM2836_SPI0_BASE_ADDRESS;
  mFvInstance->FlashOffset = 0;
  mFvInstance->DisableRuntime = 0;

  ZeroMem (SpiBuffer, sizeof (EFI_FIRMWARE_VOLUME_HEADER) * 2);
#if ((RPI_MODEL == 4) && (SPI_VARIABLES))
  /*
   * On the RPI4 there is a 512KB flash chip
   * used to store the low level bcm2711 bootstrap code
   * and the XHCI firmware on newer devices. It has between
   * ~330K and ~180K available depending on model/version
   * Possibly less as its consumed for other purposes.
   * It shares a GPIO pin with the 3.5mm audio port (pwm)
   * so accessing it causes pops, shzzzz and bzzz
   * noices that are sometimes audible even without us.
   * During reboot for example. Newer TFA's will presumably
   * help us out and disable the audio amp at shutdown
   * and leave it disabled during startup. That means
   * that this code can bzzzz if TFA hasn't assured the
   * audio is off for us.
   *
   * Runtime audio pops are audible although barely noticable
   * in Windows and DT based linux boots. Although the larger
   * problem is configuring the GPIO pins. As such we disable
   * runtime persistance if either DT boot mode, or ACPI GPIO
   * is enabled.
   */

  GpioPinFuncSet (40, GPIO_FSEL_ALT4);
  GpioPinFuncSet (41, GPIO_FSEL_ALT4);
  GpioPinFuncSet (42, GPIO_FSEL_ALT4);
  GpioPinFuncSet (43, GPIO_FSEL_ALT4);
  GpioPinFuncSet (44, GPIO_FSEL_ALT4);
  GpioPinFuncSet (45, GPIO_FSEL_ALT4);

  GpioSetPull (43, GPIO_PULL_DOWN);
  GpioSetPull (44, GPIO_PULL_DOWN);
  GpioSetPull (45, GPIO_PULL_DOWN);

  if ((MmioRead32 (mFvInstance->SpiBase + BCM2835_SPI_CLK) & 0xffff) == 0) {
    MmioWrite32 (mFvInstance->SpiBase + BCM2835_SPI_CLK, 128);
  }

  mFvInstance->FlashOffset = WalkFlashVolume ();

  if (mFvInstance->FlashOffset) {
    Status = EFI_DEVICE_ERROR;
    if (FlashRead (0, (UINT8 *)SpiBuffer, sizeof (SpiBuffer)) == sizeof (SpiBuffer)) {
      Status = ValidateFvHeader (SpiBuffer);
      if (EFI_ERROR (Status) && (RESIDENT_VPU || !PcdGetBool (PcdCapsuleOnDiskSupport))) {
        UINTN TransferLength = Length;

        DEBUG ((DEBUG_INFO, "Invalid header on SPI, recreate volume\n"));
        Status = EraseSpi (mFvInstance->FlashOffset, &TransferLength);
        if (!EFI_ERROR (Status)) {
          Status = ProgramSpi (mFvInstance->FlashOffset, (UINT8 *)BaseAddress, &TransferLength);
        }
      } else if (!EFI_ERROR (Status)) {
        UINT8 *FlashVolume = AllocatePool (Length);
        Status = EFI_OUT_OF_RESOURCES;
        if (FlashVolume != NULL) {
          Status = EFI_DEVICE_ERROR;
          if (FlashRead (0, FlashVolume, Length) == (INT32)Length) {
            CopyMem ((VOID *)BaseAddress, FlashVolume, Length);
            Status = EFI_SUCCESS;
          }

          FreePool (FlashVolume);
        }
      }
    }

    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "Unable to initialize SPI-backed variables: %r\n", Status));
      mFvInstance->FlashOffset = 0;
    }
  }
  if (!RESIDENT_VPU && PcdGetBool (PcdCapsuleOnDiskSupport)) {
    // The stock build can read a legacy store but defers SPI writes until
    // the authenticated migration has installed the new layout.
    mFvInstance->FlashOffset = 0;
  }

  GpioPinFuncSet (40, GPIO_FSEL_ALT0);
  GpioPinFuncSet (41, GPIO_FSEL_ALT0);
#endif

  Status = ValidateFvHeader (mFvInstance->VolumeHeader);
  if (!EFI_ERROR (Status)) {
    if (mFvInstance->VolumeHeader->FvLength != Length ||
        mFvInstance->VolumeHeader->BlockMap[0].Length !=
        PcdGet32 (PcdFirmwareBlockSize)) {
      Status = EFI_VOLUME_CORRUPTED;
    }
  }
  if (EFI_ERROR (Status)) {
    EFI_FIRMWARE_VOLUME_HEADER *GoodFwVolHeader;
    UINTN WriteLength;

    DEBUG ((DEBUG_INFO,
      "Variable FV header is not valid. It will be reinitialized.\n"));

    //
    // Get FvbInfo
    //
    Status = GetFvbInfo (Length, &GoodFwVolHeader);
    ASSERT_EFI_ERROR (Status);

    //
    // Erase all the blocks
    //
    Status = VarStoreErase ((UINTN)mFvInstance->FvBase, mFvInstance->FvLength);
    ASSERT_EFI_ERROR (Status);
    //
    // Write good FV header
    //
    WriteLength = GoodFwVolHeader->HeaderLength;
    Status = VarStoreWrite ((UINTN)mFvInstance->FvBase, &WriteLength,
               (UINT8*)GoodFwVolHeader);
    ASSERT_EFI_ERROR (Status);
    ASSERT (WriteLength == GoodFwVolHeader->HeaderLength);

    Status = ValidateFvHeader (mFvInstance->VolumeHeader);
    ASSERT_EFI_ERROR (Status);
  }

  MaxLbaSize = 0;
  NumOfBlocks = 0;
  for (PtrBlockMapEntry = mFvInstance->VolumeHeader->BlockMap;
       PtrBlockMapEntry->NumBlocks != 0;
       PtrBlockMapEntry++) {
    //
    // Get the maximum size of a block.
    //
    if (MaxLbaSize < PtrBlockMapEntry->Length) {
      MaxLbaSize = PtrBlockMapEntry->Length;
    }

    NumOfBlocks = NumOfBlocks + PtrBlockMapEntry->NumBlocks;
  }

  //
  // The total number of blocks in the FV. This should match:
  // PcdFlashNvStorageVariableSize + PcdFlashNvStorageFtwWorkingSize +
  // PcdFlashNvStorageFtwSpareSize + PcdNvStorageEventLogSize / PcdFirmwareBlockSize
  //
  mFvInstance->NumOfBlocks = NumOfBlocks;

  //
  // Add a FVB Protocol Instance
  //
  FvbDevice = AllocateRuntimePool (sizeof (EFI_FW_VOL_BLOCK_DEVICE));
  ASSERT (FvbDevice != NULL);
  CopyMem (FvbDevice, &mFvbDeviceTemplate, sizeof (EFI_FW_VOL_BLOCK_DEVICE));

  //
  // Set up the devicepath
  //
  if (mFvInstance->VolumeHeader->ExtHeaderOffset == 0) {
    FV_MEMMAP_DEVICE_PATH *FvMemmapDevicePath;

    //
    // FV does not contains extension header, then produce MEMMAP_DEVICE_PATH
    //
    FvMemmapDevicePath = AllocateCopyPool (sizeof (FV_MEMMAP_DEVICE_PATH),
                           &mFvMemmapDevicePathTemplate);
    FvMemmapDevicePath->MemMapDevPath.StartingAddress = mFvInstance->FvBase;
    FvMemmapDevicePath->MemMapDevPath.EndingAddress = mFvInstance->FvBase +
      mFvInstance->FvLength - 1;
    FvbDevice->DevicePath = (EFI_DEVICE_PATH_PROTOCOL*)FvMemmapDevicePath;
  } else {
    FV_PIWG_DEVICE_PATH *FvPiwgDevicePath;

    FvPiwgDevicePath = AllocateCopyPool (sizeof (FV_PIWG_DEVICE_PATH),
                         &mFvPIWGDevicePathTemplate);
    CopyGuid (&FvPiwgDevicePath->FvDevPath.FvName,
      (GUID*)(UINTN)(mFvInstance->FvBase + mFvInstance->VolumeHeader->ExtHeaderOffset));
    FvbDevice->DevicePath = (EFI_DEVICE_PATH_PROTOCOL*)FvPiwgDevicePath;
  }

  //
  // Module type specific hook.
  //
  InstallProtocolInterfaces (FvbDevice);
#if (RPI_MODEL == 4) && SPI_VARIABLES
  if (PcdGetBool (PcdCapsuleOnDiskSupport) && (mFvInstance->FvLength == SIZE_128KB) &&
      (mBootFlash.Migration ? CanMigrateBootFlash () : (mFvInstance->FlashOffset == RPI_BOOT_FLASH_VAR_OFFSET))) {
    EFI_EVENT LockEvent;

    Status = gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, LockBootFlash, NULL,
                                &gEfiEndOfDxeEventGroupGuid, &LockEvent);
    if (!EFI_ERROR (Status)) {
      Status = gBS->InstallProtocolInterface (&ImageHandle, &gRaspberryPiBootFlashProtocolGuid,
                                             EFI_NATIVE_INTERFACE, &mBootFlash);
      if (EFI_ERROR (Status)) {
        gBS->CloseEvent (LockEvent);
      }
    }

    ASSERT_EFI_ERROR (Status);
  }
#endif

  //
  // Set several PCD values to point to flash.
  //
  PcdStatus = PcdSet64S (PcdFlashNvStorageVariableBase64,
                (UINTN)PcdGet32 (PcdNvStorageVariableBase));
  ASSERT_RETURN_ERROR (PcdStatus);
  PcdStatus = PcdSet32S (PcdFlashNvStorageFtwWorkingBase,
                PcdGet32 (PcdNvStorageFtwWorkingBase));
  ASSERT_RETURN_ERROR (PcdStatus);
  PcdStatus = PcdSet32S (PcdFlashNvStorageFtwSpareBase,
                PcdGet32 (PcdNvStorageFtwSpareBase));
  ASSERT_RETURN_ERROR (PcdStatus);

  InstallFSNotifyHandler ();
  InstallDumpVarEventHandlers ();
  InstallVirtualAddressChangeHandler ();

  return EFI_SUCCESS;
}
