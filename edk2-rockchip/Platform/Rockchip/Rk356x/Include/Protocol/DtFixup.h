/** @file
 *
 *  EFI_DT_FIXUP_PROTOCOL: a loader that brings its own device tree asks
 *  the firmware to apply its fix-ups to it before it installs it.
 *
 *  The interface of U-Boot's include/efi_dt_fixup.h, which systemd-stub,
 *  stubble and other device tree loaders look for.  Not in the UEFI
 *  specification.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef DT_FIXUP_PROTOCOL_H_
#define DT_FIXUP_PROTOCOL_H_

#define EFI_DT_FIXUP_PROTOCOL_GUID \
  { 0xe617d64c, 0xfe08, 0x46da, { 0xf4, 0xdc, 0xbb, 0xd5, 0x87, 0x0c, 0x73, 0x00 } }

#define EFI_DT_FIXUP_PROTOCOL_REVISION  0x00010000

/* Add nodes and update properties */
#define EFI_DT_APPLY_FIXUPS  0x00000001
/* Reserve the memory of the reserve map and of /reserved-memory */
#define EFI_DT_RESERVE_MEMORY  0x00000002
/* Install the tree as the FDT configuration table */
#define EFI_DT_INSTALL_TABLE  0x00000004

#define EFI_DT_ALL  (EFI_DT_APPLY_FIXUPS | EFI_DT_RESERVE_MEMORY | EFI_DT_INSTALL_TABLE)

typedef struct _EFI_DT_FIXUP_PROTOCOL EFI_DT_FIXUP_PROTOCOL;

/**
  Apply the firmware's fix-ups to a device tree.

  @param[in]      This        This protocol.
  @param[in,out]  Fdt         The device tree, in a buffer of *BufferSize bytes.
  @param[in,out]  BufferSize  The size of that buffer; on EFI_BUFFER_TOO_SMALL
                              the size needed.
  @param[in]      Flags       EFI_DT_* flags, at least one.

  @retval EFI_SUCCESS            Done.
  @retval EFI_INVALID_PARAMETER  A NULL pointer, unknown flags, or not a
                                 device tree.
  @retval EFI_BUFFER_TOO_SMALL   The buffer has no room for the fix-ups.
**/
typedef
EFI_STATUS
(EFIAPI *EFI_DT_FIXUP)(
  IN     EFI_DT_FIXUP_PROTOCOL  *This,
  IN OUT VOID                   *Fdt,
  IN OUT UINTN                  *BufferSize,
  IN     UINT32                 Flags
  );

struct _EFI_DT_FIXUP_PROTOCOL {
  UINT64          Revision;
  EFI_DT_FIXUP    Fixup;
};

extern EFI_GUID  gEfiDtFixupProtocolGuid;

#endif // DT_FIXUP_PROTOCOL_H_
