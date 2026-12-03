/** @file
  Boot-services access to the RPi4 resident boot EEPROM records.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef RPI_BOOT_FLASH_H_
#define RPI_BOOT_FLASH_H_

#define RPI_BOOT_FLASH_IMAGE_SIZE   0x80000
#define RPI_BOOT_FLASH_RECORD_SIZE  0x4F000
#define RPI_BOOT_FLASH_VAR_OFFSET   0x50000
#define RPI_BOOT_FLASH_RESERVED_OFFSET 0x7F000

typedef
EFI_STATUS
(EFIAPI *RPI_BOOT_FLASH_VALIDATE) (
  IN CONST UINT8 *Image,
  IN UINTN       ImageSize
  );

typedef
EFI_STATUS
(EFIAPI *RPI_BOOT_FLASH_UPDATE) (
  IN CONST UINT8 *Image,
  IN UINTN       ImageSize
  );

typedef struct {
  RPI_BOOT_FLASH_VALIDATE Validate;
  RPI_BOOT_FLASH_UPDATE   Update;
  BOOLEAN                 Migration;
  BOOLEAN                 UpdateApplied;
} RASPBERRY_PI_BOOT_FLASH_PROTOCOL;

extern EFI_GUID gRaspberryPiBootFlashProtocolGuid;

#endif
