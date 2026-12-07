/** @file
 *
 *  Secondary System Description Table (SSDT) for the firmware TPM
 *
 *  The replacement VPU firmware's development TPM (ftpm.fd on VPU core 1),
 *  a TPM 2.0 Command Response Buffer at RPI_FTPM_CRB_BASE (see Tpm2.aslc).
 *  The CRB start method _DSM rings the VPU through the AML PCC subspace.
 *  ConfigDxe installs this table only with the TPM2 table.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <IndustryStandard/Acpi.h>
#include <IndustryStandard/RpiMbox.h>

#include "AcpiTables.h"

DefinitionBlock (__FILE__, "SSDT", 5, "RPIFDN", "RPI4FTPM", 2)
{
  External (\_SB_.PCRQ, MethodObj)

  Scope (\_SB_)
  {
    Device (TPM0)
    {
      Name (_HID, "MSFT0101")
      Name (_CID, "MSFT0101")
      Name (_UID, 0)
      Name (_STR, Unicode ("VPU firmware TPM (development, not secure)"))

      Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, RPI_FTPM_CRB_BASE, RPI_FTPM_CRB_BYTES)
      })

      Method (_STA, 0, NotSerialized)
      {
        Return (0xF)
      }

      // TCG CRB start method: function 1 starts the command in the CRB.
      Method (_DSM, 4, Serialized)
      {
        If (LEqual (Arg0, ToUUID ("6bbf6cab-5463-4714-b7cd-f0203c0368d4"))) {
          If (LEqual (Arg2, Zero)) {
            Return (Buffer (One) { 0x03 })    // functions 0 and 1
          }
          If (LEqual (Arg2, One)) {
            If (\_SB.PCRQ (RPI_PCC_TPM_ID, RPI_PCC_TPM_START, Zero)) {
              Return (Zero)
            }
            Return (One)
          }
        }
        Return (Buffer (One) { 0x00 })
      }
    }
  }
}
