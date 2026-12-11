/** @file
  Install an authenticated RPi4 firmware pair, with EDK2 on SD and the
  VPU boot record chain in SPI.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <PiDxe.h>
#include <Guid/FileInfo.h>
#include <Guid/SystemResourceTable.h>
#include <Pi/PiFirmwareVolume.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/FileHandleLib.h>
#include <Library/FmpDeviceLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PcdLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/DevicePath.h>
#include <Protocol/RpiBootFlash.h>
#include <Protocol/RpiFirmware.h>
#include <Protocol/RpiMmcHost.h>
#include <Protocol/SimpleFileSystem.h>

#define FIRMWARE_FILE L"RPI_EFI.fd"
#define STAGED_FILE   L"RPI_EFI.NEW"
#define BACKUP_FILE   L"RPI_EFI.BAK"

// The file ends at the FTW spare region, before the optional RAM reservation.
#define FIRMWARE_FILE_SIZE (FixedPcdGet32 (PcdNvStorageFtwSpareBase) + \
                            FixedPcdGet32 (PcdFlashNvStorageFtwSpareSize) - \
                            FixedPcdGet64 (PcdFdBaseAddress))

#define PAYLOAD_SIGNATURE SIGNATURE_32 ('R', 'P', 'U', '1')
#define PAYLOAD_VERSION            1
#define PAYLOAD_MIGRATION_VERSION  2

typedef struct {
  UINT32 Signature;
  UINT32 FormatVersion;
  UINT64 BoardSerial;
} RPI4_UPDATE_HEADER;

STATIC CONST EFI_GUID mArasanGuid = ARASAN_MMC_DXE_FILE_GUID;
STATIC CONST EFI_GUID mSdHostGuid = SDHOST_MMC_DXE_FILE_GUID;

STATIC
EFI_STATUS
CompareFile (
  IN EFI_FILE_PROTOCOL *File,
  IN UINT64            Offset,
  IN CONST UINT8       *Data,
  IN UINTN             Size
  )
{
  EFI_STATUS Status;
  UINTN Length;
  UINT8 Buffer[SIZE_4KB];

  Status = File->SetPosition (File, Offset);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  while (Size != 0) {
    Length = MIN (Size, sizeof (Buffer));
    Status = File->Read (File, &Length, Buffer);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    if ((Length != MIN (Size, sizeof (Buffer))) ||
        (CompareMem (Data, Buffer, Length) != 0)) {
      return EFI_COMPROMISED_DATA;
    }

    Data += Length;
    Size -= Length;
  }

  return EFI_SUCCESS;
}


STATIC
BOOLEAN
IsOnboardSd (
  IN EFI_HANDLE Handle
  )
{
  EFI_DEVICE_PATH_PROTOCOL *Path;
  VENDOR_DEVICE_PATH       *VendorPath;

  Path = DevicePathFromHandle (Handle);
  if ((Path == NULL) ||
      (DevicePathType (Path) != HARDWARE_DEVICE_PATH) ||
      (DevicePathSubType (Path) != HW_VENDOR_DP) ||
      (DevicePathNodeLength (Path) != sizeof (VENDOR_DEVICE_PATH))) {
    return FALSE;
  }

  VendorPath = (VENDOR_DEVICE_PATH *)Path;
  return CompareGuid (&VendorPath->Guid, &mArasanGuid) ||
         CompareGuid (&VendorPath->Guid, &mSdHostGuid);
}


//
// The OS ESP may be on USB or NVMe. Locate the unique onboard SD FAT volume
// with a complete RPi4 firmware image.
//
STATIC
EFI_STATUS
OpenFirmwareVolume (
  OUT EFI_FILE_PROTOCOL **Root
  )
{
  EFI_STATUS                       Status;
  EFI_HANDLE                       *Handles;
  UINTN                            Count;
  UINTN                            Index;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *FileSystem;
  EFI_FILE_PROTOCOL                *Directory;
  EFI_FILE_PROTOCOL                *File;
  UINT64                           Size;
  UINTN                            HeaderSize;
  EFI_FIRMWARE_VOLUME_HEADER       FvHeader;

  *Root = NULL;
  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid,
                                    NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  for (Index = 0; Index < Count; Index++) {
    if (!IsOnboardSd (Handles[Index])) {
      continue;
    }

    Status = gBS->HandleProtocol (Handles[Index], &gEfiSimpleFileSystemProtocolGuid,
                                  (VOID **)&FileSystem);
    if (EFI_ERROR (Status) || EFI_ERROR (FileSystem->OpenVolume (FileSystem, &Directory))) {
      continue;
    }

    Status = Directory->Open (Directory, &File, FIRMWARE_FILE, EFI_FILE_MODE_READ, 0);
    if (!EFI_ERROR (Status)) {
      Status = FileHandleGetSize (File, &Size);
      if (!EFI_ERROR (Status) && (Size >= FIRMWARE_FILE_SIZE) && (Size <= PcdGet32 (PcdFdSize))) {
        Status = File->SetPosition (File, PcdGet64 (PcdFvBaseAddress) - PcdGet64 (PcdFdBaseAddress));
        if (!EFI_ERROR (Status)) {
          HeaderSize = sizeof (FvHeader);
          Status = File->Read (File, &HeaderSize, &FvHeader);
          if (!EFI_ERROR (Status) &&
              ((HeaderSize != sizeof (FvHeader)) || (FvHeader.Signature != EFI_FVH_SIGNATURE) ||
               (FvHeader.FvLength != PcdGet32 (PcdFvSize)))) {
            Status = EFI_COMPROMISED_DATA;
          }
        }
      } else {
        Status = EFI_NOT_FOUND;
      }

      File->Close (File);
    }

    if (EFI_ERROR (Status)) {
      Directory->Close (Directory);
      continue;
    }

    if (*Root != NULL) {
      (*Root)->Close (*Root);
      *Root = NULL;
      Directory->Close (Directory);
      FreePool (Handles);
      return EFI_ACCESS_DENIED;
    }

    *Root = Directory;
  }

  FreePool (Handles);
  return (*Root == NULL) ? EFI_NOT_FOUND : EFI_SUCCESS;
}


STATIC
EFI_STATUS
RenameFile (
  IN EFI_FILE_PROTOCOL *File,
  IN CONST CHAR16      *Name
  )
{
  EFI_FILE_INFO *CurrentInfo;
  EFI_FILE_INFO *NewInfo;
  EFI_STATUS    Status;
  UINTN         Size;

  CurrentInfo = FileHandleGetInfo (File);
  if (CurrentInfo == NULL) {
    return EFI_DEVICE_ERROR;
  }

  Size = SIZE_OF_EFI_FILE_INFO + StrSize (Name);
  NewInfo = AllocatePool (Size);
  if (NewInfo == NULL) {
    FreePool (CurrentInfo);
    return EFI_OUT_OF_RESOURCES;
  }

  CopyMem (NewInfo, CurrentInfo, SIZE_OF_EFI_FILE_INFO);
  NewInfo->Size = Size;
  StrCpyS (NewInfo->FileName, StrSize (Name) / sizeof (CHAR16), Name);
  Status = File->SetInfo (File, &gEfiFileInfoGuid, Size, NewInfo);
  FreePool (NewInfo);
  FreePool (CurrentInfo);
  return Status;
}


STATIC
EFI_STATUS
DeleteExisting (
  IN EFI_FILE_PROTOCOL *Root,
  IN CHAR16            *Name
  )
{
  EFI_FILE_PROTOCOL *File;
  EFI_STATUS        Status;

  Status = Root->Open (Root, &File, Name, EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0);
  if (Status == EFI_NOT_FOUND) {
    return EFI_SUCCESS;
  }

  if (EFI_ERROR (Status)) {
    return Status;
  }

  return (File->Delete (File) == EFI_SUCCESS) ? EFI_SUCCESS : EFI_DEVICE_ERROR;
}


STATIC
EFI_STATUS
StageFirmware (
  IN  EFI_FILE_PROTOCOL *Root,
  IN  CONST UINT8       *Image,
  OUT EFI_FILE_PROTOCOL **Staged
  )
{
  EFI_STATUS Status;
  UINTN      Size;

  Status = DeleteExisting (Root, STAGED_FILE);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = Root->Open (Root, Staged, STAGED_FILE,
                       EFI_FILE_MODE_CREATE | EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Size = FIRMWARE_FILE_SIZE;
  Status = (*Staged)->Write (*Staged, &Size, (VOID *)Image);
  if (!EFI_ERROR (Status)) {
    Status = (Size == FIRMWARE_FILE_SIZE) ? (*Staged)->Flush (*Staged) : EFI_VOLUME_FULL;
  }

  if (!EFI_ERROR (Status)) {
    Status = CompareFile (*Staged, 0, Image, Size);
  }

  if (EFI_ERROR (Status)) {
    (*Staged)->Close (*Staged);
    *Staged = NULL;
  }

  return Status;
}


//
// Resident VPU firmware loads its handoff DTB from the same SD volume.
// Check the first file it would try before replacing the stock boot code.
//
STATIC
EFI_STATUS
CheckMigrationDtb (
  IN EFI_FILE_PROTOCOL *Root
  )
{
  STATIC CHAR16     *DtbFiles[] = {
    L"rpi4.dtb",
    L"rpi4-stub.dtb",
    L"bcm2711-rpi-4-b.dtb"
  };
  EFI_FILE_PROTOCOL *File;
  EFI_STATUS        Status;
  UINT32            Header[2];
  UINT64            FileSize;
  UINT32            TotalSize;
  UINTN             Length;
  UINTN             Index;

  for (Index = 0; Index < ARRAY_SIZE (DtbFiles); Index++) {
    Status = Root->Open (Root, &File, DtbFiles[Index], EFI_FILE_MODE_READ, 0);
    if (Status == EFI_NOT_FOUND) {
      continue;
    }

    if (EFI_ERROR (Status)) {
      return Status;
    }

    Length = sizeof (Header);
    Status = File->Read (File, &Length, Header);
    if (!EFI_ERROR (Status)) {
      Status = FileHandleGetSize (File, &FileSize);
    }

    File->Close (File);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    if (Length != sizeof (Header)) {
      return EFI_COMPROMISED_DATA;
    }

    TotalSize = SwapBytes32 (Header[1]);
    if ((SwapBytes32 (Header[0]) != 0xD00DFEED) ||
        (TotalSize < 40) || (TotalSize > FileSize) || (FileSize < 1000) ||
        (FileSize > SIZE_64KB)) {
      return EFI_COMPROMISED_DATA;
    }

    return EFI_SUCCESS;
  }

  return EFI_NOT_FOUND;
}


STATIC
EFI_STATUS
InstallFirmware (
  IN RASPBERRY_PI_BOOT_FLASH_PROTOCOL *Flash,
  IN CONST UINT8                     *EfiImage,
  IN CONST UINT8                     *BootRecords,
  IN UINTN                           BootRecordsSize,
  IN EFI_FIRMWARE_MANAGEMENT_UPDATE_IMAGE_PROGRESS Progress OPTIONAL
  )
{
  EFI_STATUS        Status;
  EFI_STATUS        RollbackStatus;
  EFI_FILE_PROTOCOL *Root;
  EFI_FILE_PROTOCOL *Old;
  EFI_FILE_PROTOCOL *Staged;
  BOOLEAN           BackedUp;
  BOOLEAN           Activated;
  BOOLEAN           SpiRollbackFailed;

  Status = OpenFirmwareVolume (&Root);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (Flash->Migration) {
    Status = CheckMigrationDtb (Root);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "RPi4 migration requires a compatible SD device tree: %r\n", Status));
      Root->Close (Root);
      return Status;
    }
  }

  Old = NULL;
  Staged = NULL;
  BackedUp = FALSE;
  Activated = FALSE;
  SpiRollbackFailed = FALSE;
  Status = Root->Open (Root, &Old, FIRMWARE_FILE, EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0);
  if (!EFI_ERROR (Status)) {
    Status = StageFirmware (Root, EfiImage, &Staged);
  }

  if (!EFI_ERROR (Status)) {
    Status = DeleteExisting (Root, BACKUP_FILE);
  }

  if (!EFI_ERROR (Status)) {
    Status = RenameFile (Old, BACKUP_FILE);
    BackedUp = !EFI_ERROR (Status);
  }

  if (!EFI_ERROR (Status)) {
    Status = RenameFile (Staged, FIRMWARE_FILE);
    Activated = !EFI_ERROR (Status);
  }

  if (!EFI_ERROR (Status)) {
    Status = Root->Flush (Root);
  }

  if (!EFI_ERROR (Status)) {
    if (Progress != NULL) {
      Progress (40);
    }

    Status = Flash->Update (BootRecords, BootRecordsSize);
    SpiRollbackFailed = (Status == EFI_ABORTED);
  }

  if (EFI_ERROR (Status) && BackedUp && !SpiRollbackFailed) {
    RollbackStatus = EFI_SUCCESS;
    if (Activated) {
      RollbackStatus = RenameFile (Staged, STAGED_FILE);
    }

    if (!EFI_ERROR (RollbackStatus)) {
      RollbackStatus = RenameFile (Old, FIRMWARE_FILE);
    }

    if (!EFI_ERROR (RollbackStatus)) {
      RollbackStatus = Root->Flush (Root);
    }

    if (EFI_ERROR (RollbackStatus)) {
      DEBUG ((DEBUG_ERROR, "RPi4 SD firmware rollback failed: %r\n", RollbackStatus));
      Status = EFI_ABORTED;
    }
  }

  if (Staged != NULL) {
    Staged->Close (Staged);
  }

  if (Old != NULL) {
    Old->Close (Old);
  }

  Root->Close (Root);
  return Status;
}


STATIC
EFI_STATUS
ValidatePayload (
  IN  CONST VOID                         *Image,
  IN  UINTN                              ImageSize,
  OUT RASPBERRY_PI_BOOT_FLASH_PROTOCOL   **Flash
  )
{
  EFI_STATUS                      Status;
  RASPBERRY_PI_FIRMWARE_PROTOCOL  *Firmware;
  RPI4_UPDATE_HEADER              Header;
  UINT64                          Serial;
  UINTN                           FdSize;
  EFI_FIRMWARE_VOLUME_HEADER      FvHeader;

  FdSize = FIRMWARE_FILE_SIZE;
  if ((Image == NULL) || (ImageSize <= sizeof (Header) + FdSize) ||
      (ImageSize >= sizeof (Header) + FdSize + RPI_BOOT_FLASH_RECORD_SIZE)) {
    return EFI_INVALID_PARAMETER;
  }

  CopyMem (&Header, Image, sizeof (Header));
  if ((Header.Signature != PAYLOAD_SIGNATURE) ||
      ((Header.FormatVersion != PAYLOAD_VERSION) &&
       (Header.FormatVersion != PAYLOAD_MIGRATION_VERSION))) {
    return EFI_INCOMPATIBLE_VERSION;
  }

  CopyMem (&FvHeader,
           (CONST UINT8 *)Image + sizeof (Header) + PcdGet64 (PcdFvBaseAddress) - PcdGet64 (PcdFdBaseAddress),
           sizeof (FvHeader));
  if ((FvHeader.Signature != EFI_FVH_SIGNATURE) || (FvHeader.FvLength != PcdGet32 (PcdFvSize))) {
    return EFI_COMPROMISED_DATA;
  }

  Status = gBS->LocateProtocol (&gRaspberryPiFirmwareProtocolGuid, NULL, (VOID **)&Firmware);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  //
  // A zero serial marks a payload for any board that runs this firmware.
  // Its boot record is authenticated with the key those boards share.
  //
  if (Header.BoardSerial != 0) {
    Status = Firmware->GetSerial (&Serial);
    if (EFI_ERROR (Status) || (Serial != Header.BoardSerial)) {
      return EFI_UNSUPPORTED;
    }
  }

  Status = gBS->LocateProtocol (&gRaspberryPiBootFlashProtocolGuid, NULL, (VOID **)Flash);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if ((*Flash)->Migration != (Header.FormatVersion == PAYLOAD_MIGRATION_VERSION)) {
    return EFI_INCOMPATIBLE_VERSION;
  }

  return (*Flash)->Validate ((CONST UINT8 *)Image + sizeof (Header) + FdSize,
                            ImageSize - sizeof (Header) - FdSize);
}


EFI_STATUS
EFIAPI
RegisterFmpInstaller (
  IN FMP_DEVICE_LIB_REGISTER_FMP_INSTALLER Function
  )
{
  return EFI_UNSUPPORTED;
}

EFI_STATUS
EFIAPI
RegisterFmpUninstaller (
  IN FMP_DEVICE_LIB_REGISTER_FMP_UNINSTALLER Function
  )
{
  return EFI_UNSUPPORTED;
}

EFI_STATUS
EFIAPI
FmpDeviceSetContext (
  IN EFI_HANDLE Handle,
  IN OUT VOID   **Context
  )
{
  return EFI_UNSUPPORTED;
}

EFI_STATUS
EFIAPI
FmpDeviceGetSize (
  OUT UINTN *Size
  )
{
  *Size = FIRMWARE_FILE_SIZE + RPI_BOOT_FLASH_RECORD_SIZE + sizeof (RPI4_UPDATE_HEADER);
  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
FmpDeviceGetImageTypeIdGuidPtr (
  OUT EFI_GUID **Guid
  )
{
  *Guid = PcdGetPtr (PcdSystemFmpCapsuleImageTypeIdGuid);
  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
FmpDeviceGetAttributes (
  OUT UINT64 *Supported,
  OUT UINT64 *Setting
  )
{
  *Supported = IMAGE_ATTRIBUTE_RESET_REQUIRED | IMAGE_ATTRIBUTE_IN_USE;
  *Setting = *Supported;
  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
FmpDeviceGetLowestSupportedVersion (
  OUT UINT32 *LowestSupportedVersion
  )
{
  *LowestSupportedVersion = PcdGet32 (PcdSystemFirmwareVersion);
  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
FmpDeviceGetVersionString (
  OUT CHAR16 **VersionString
  )
{
  *VersionString = NULL;
  return EFI_UNSUPPORTED;
}

EFI_STATUS
EFIAPI
FmpDeviceGetVersion (
  OUT UINT32 *Version
  )
{
  *Version = PcdGet32 (PcdSystemFirmwareVersion);
  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
FmpDeviceGetHardwareInstance (
  OUT UINT64 *HardwareInstance
  )
{
  return EFI_UNSUPPORTED;
}

EFI_STATUS
EFIAPI
FmpDeviceGetImage (
  OUT    VOID  *Image,
  IN OUT UINTN *ImageSize
  )
{
  return EFI_UNSUPPORTED;
}

EFI_STATUS
EFIAPI
FmpDeviceCheckImageWithStatus (
  IN  CONST VOID *Image,
  IN  UINTN      ImageSize,
  OUT UINT32     *ImageUpdatable,
  OUT UINT32     *LastAttemptStatus
  )
{
  RASPBERRY_PI_BOOT_FLASH_PROTOCOL *Flash;
  EFI_STATUS Status;

  Status = ValidatePayload (Image, ImageSize, &Flash);
  *ImageUpdatable = EFI_ERROR (Status) ? IMAGE_UPDATABLE_INVALID : IMAGE_UPDATABLE_VALID;
  *LastAttemptStatus = EFI_ERROR (Status) ? LAST_ATTEMPT_STATUS_ERROR_INVALID_FORMAT :
                                           LAST_ATTEMPT_STATUS_SUCCESS;
  return Status;
}

EFI_STATUS
EFIAPI
FmpDeviceCheckImage (
  IN  CONST VOID *Image,
  IN  UINTN      ImageSize,
  OUT UINT32     *ImageUpdatable
  )
{
  UINT32 LastAttemptStatus;

  return FmpDeviceCheckImageWithStatus (Image, ImageSize, ImageUpdatable, &LastAttemptStatus);
}

EFI_STATUS
EFIAPI
FmpDeviceSetImageWithStatus (
  IN  CONST VOID                                     *Image,
  IN  UINTN                                          ImageSize,
  IN  CONST VOID                                     *VendorCode        OPTIONAL,
  IN  EFI_FIRMWARE_MANAGEMENT_UPDATE_IMAGE_PROGRESS   Progress          OPTIONAL,
  IN  UINT32                                         CapsuleFwVersion,
  OUT CHAR16                                         **AbortReason,
  OUT UINT32                                         *LastAttemptStatus
  )
{
  EFI_STATUS Status;
  RASPBERRY_PI_BOOT_FLASH_PROTOCOL *Flash;
  CONST UINT8 *EfiImage;
  UINTN FdSize;

  *AbortReason = NULL;
  *LastAttemptStatus = LAST_ATTEMPT_STATUS_ERROR_UNSUCCESSFUL;
  if (CapsuleFwVersion <= PcdGet32 (PcdSystemFirmwareVersion)) {
    return EFI_INCOMPATIBLE_VERSION;
  }

  Status = ValidatePayload (Image, ImageSize, &Flash);
  if (!EFI_ERROR (Status) && Flash->UpdateApplied) {
    return EFI_ALREADY_STARTED;
  }

  if (!EFI_ERROR (Status)) {
    FdSize = FIRMWARE_FILE_SIZE;
    EfiImage = (CONST UINT8 *)Image + sizeof (RPI4_UPDATE_HEADER);
    Status = InstallFirmware (Flash, EfiImage, EfiImage + FdSize,
                              ImageSize - sizeof (RPI4_UPDATE_HEADER) - FdSize, Progress);
  }

  if (!EFI_ERROR (Status)) {
    *LastAttemptStatus = LAST_ATTEMPT_STATUS_SUCCESS;
  }

  return Status;
}

EFI_STATUS
EFIAPI
FmpDeviceSetImage (
  IN  CONST VOID                                     *Image,
  IN  UINTN                                          ImageSize,
  IN  CONST VOID                                     *VendorCode        OPTIONAL,
  IN  EFI_FIRMWARE_MANAGEMENT_UPDATE_IMAGE_PROGRESS   Progress          OPTIONAL,
  IN  UINT32                                         CapsuleFwVersion,
  OUT CHAR16                                         **AbortReason
  )
{
  UINT32 LastAttemptStatus;

  return FmpDeviceSetImageWithStatus (Image, ImageSize, VendorCode, Progress, CapsuleFwVersion,
                                     AbortReason, &LastAttemptStatus);
}

EFI_STATUS
EFIAPI
FmpDeviceLock (
  VOID
  )
{
  return EFI_SUCCESS;
}
