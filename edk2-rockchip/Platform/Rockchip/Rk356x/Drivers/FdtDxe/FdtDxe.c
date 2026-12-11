/** @file
 *
 *  The device tree handed to the OS: the one the loader passed in, with
 *  the firmware's fix-ups, or a DTB and overlays from the boot disk.
 *
 *  Copyright (c) 2021, Jared McNeill <jmcneill@invisible.ca>
 *  Copyright (c) 2017,2021 Andrey Warkentin <andrey.warkentin@gmail.com>
 *  Copyright (c) 2016, Linaro, Ltd. All rights reserved.
 *  Copyright (c) 2023-2025, Mario Bălănică <mariobalanica02@gmail.com>
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/
#include <PiDxe.h>

#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/DsiPanelLib.h>
#include <Library/DxeServicesLib.h>
#include <Library/FdtLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <IndustryStandard/Rk356x.h>
#include <Protocol/DtFixup.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/SimpleFileSystem.h>
#include <Guid/Fdt.h>
#include <Guid/FileInfo.h>
#include <ConfigVars.h>

/* ConfigDxeFormSetGuid.h is private to ConfigDxe; the GUID is in the DEC */
extern EFI_GUID  gConfigDxeFormSetGuid;

#define MAX_PATH_LENGTH  512

/*
 * Room for the fix-ups: the force-GOP clock keep-alive nodes, the
 * simple-framebuffer node and the DSI touch node take a few KiB.
 */
#define FDT_FIXUP_ROOM  SIZE_16KB

//
// Assume the FDT ends with a strings block.
// See https://devicetree-specification.readthedocs.io/en/stable/flattened-format.html
//
#define FdtUsedSize(Fdt)  (FdtOffsetDtStrings (Fdt) + FdtSizeDtStrings (Fdt))

STATIC VOID  *mPlatformFdt;
STATIC VOID  *mLoadedImageEventRegistration;

STATIC
EFI_STATUS
FdtOpenIntoAlloc (
  IN OUT  VOID   **Fdt,
  OUT     VOID   **DestinationFdt  OPTIONAL,
  IN      UINTN  Size
  )
{
  VOID   *NewFdt;
  INT32  Ret;

  NewFdt = AllocatePool (Size);
  if (NewFdt == NULL) {
    DEBUG ((DEBUG_ERROR, "FdtDxe: no memory for a %u byte FDT\n", Size));
    return EFI_OUT_OF_RESOURCES;
  }

  Ret = FdtOpenInto (*Fdt, NewFdt, (INT32)Size);
  if (Ret != 0) {
    DEBUG ((DEBUG_ERROR, "FdtDxe: FdtOpenInto: %a\n", FdtStrerror (Ret)));
    FreePool (NewFdt);
    return EFI_LOAD_ERROR;
  }

  if (DestinationFdt != NULL) {
    *DestinationFdt = NewFdt;
  } else {
    FreePool (*Fdt);
    *Fdt = NewFdt;
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
CleanMemoryNodes (
  IN VOID  *Fdt
  )
{
  INT32  Node;
  INT32  Retval;

  /*
   * Remove bogus memory nodes which can make the booted
   * OS go crazy and ignore the UEFI map.  All of them: a tree
   * from a loader may have one per bank.
   */
  for (Node = FdtPathOffset (Fdt, "/memory"); Node >= 0; Node = FdtPathOffset (Fdt, "/memory")) {
    DEBUG ((DEBUG_INFO, "Removing bogus /%a\n", FdtGetName (Fdt, Node, NULL)));
    Retval = FdtDelNode (Fdt, Node);
    if (Retval != 0) {
      DEBUG ((DEBUG_ERROR, "Failed to remove /memory\n"));
      return EFI_NOT_FOUND;
    }
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
FixUartSpeed (
  IN VOID  *Fdt
  )
{
  INT32        Node;
  CONST CHAR8  *StdOutPath;
  CHAR8        Buf[80];
  UINT8        UartIndex;

  Node = FdtPathOffset (Fdt, "/chosen");
  if (Node < 0) {
    return EFI_SUCCESS;
  }

  StdOutPath = FdtGetProp (Fdt, Node, "stdout-path", NULL);
  if (StdOutPath == NULL) {
    return EFI_SUCCESS;
  }

  if (FixedPcdGet64 (PcdSerialRegisterBase) == UART_BASE (0)) {
    UartIndex = 0;
  } else {
    UartIndex = 1 + (FixedPcdGet64 (PcdSerialRegisterBase) - UART_BASE (1)) / 0x10000;
  }

  AsciiSPrint (Buf, sizeof (Buf), "serial%u:%lun8", UartIndex, FixedPcdGet64 (PcdUartDefaultBaudRate));
  FdtSetPropString (Fdt, Node, "stdout-path", Buf);

  return EFI_SUCCESS;
}

#ifdef QUARTZ64
STATIC
EFI_STATUS
FixMultiPhy1Mode (
  IN VOID  *Fdt
  )
{
  INT32  Node;

  Node = FdtPathOffset (Fdt, "/sata@fc400000");
  if (Node < 0) {
    DEBUG ((DEBUG_ERROR, "Node /sata@fc400000 not found"));
    return EFI_SUCCESS;
  }

  FdtSetPropString (
    Fdt,
    Node,
    "status",
    PcdGet32 (PcdMultiPhy1Mode) == MULTIPHY_MODE_SEL_SATA ? "okay" : "disabled"
    );

  Node = FdtPathOffset (Fdt, "/usb@fd000000");
  if (Node < 0) {
    DEBUG ((DEBUG_ERROR, "Node /usb@fd000000 not found"));
    return EFI_SUCCESS;
  }

  FdtSetPropString (
    Fdt,
    Node,
    "status",
    PcdGet32 (PcdMultiPhy1Mode) == MULTIPHY_MODE_SEL_USB3 ? "okay" : "disabled"
    );

  return EFI_SUCCESS;
}

#endif

/*
 * ---------------------------------------------------------------------
 * Force UEFI GOP Display
 * ---------------------------------------------------------------------
 *
 * Lets a kernel without a driver for the screen keep the firmware's
 * picture:
 *
 *  1. a "simple-framebuffer" node under /chosen describes the buffer the
 *     VOP is scanning out, as it is scanned out;
 *  2. the VOP, its IOMMU, the MIPI DSI hosts and their D-PHYs, HDMI, the
 *     display-subsystem and HDMI audio are disabled, so no driver resets
 *     the hardware;
 *  3. their power domain (PD_VO) is disabled, so rockchip-pm-domain does
 *     not register it and genpd cannot power it off as unused;
 *  4. every clock those nodes and the power domain name is held on by a
 *     "regulator-fixed-clock" node, so "clk: Disabling unused clocks"
 *     does not stop the pixel clock and the buses.
 *
 * The clocks are read from the nodes themselves, not from a table: the
 * DSI host and D-PHY the firmware drives are disabled in the mainline
 * tree, so nothing else would name their clocks.
 *
 * The framebuffer itself is EfiRuntimeServicesData (DisplayDxe), which
 * Linux keeps out of its memory (nomap), so it needs no reserved-memory
 * node.
 */

STATIC CONST CHAR8  *mDisplayCompatibles[] = {
  "rockchip,rk3566-vop",
  "rockchip,rk3568-vop",
  "rockchip,rk3568-mipi-dsi",
  "rockchip,rk3568-dw-hdmi",
  "rockchip,display-subsystem",
};

/* Properties whose phandles name more nodes to disable, and their cells */
STATIC CONST CHAR8  *mDisplayLinks[][2] = {
  { "iommus", "#iommu-cells" },
  { "phys",   "#phy-cells"   },
};

#define MAX_KEEP_CLOCKS     32
#define MAX_DISPLAY_NODES   24

typedef struct {
  UINT32    Phandle;
  UINT32    Cells;
  UINT32    Args[2];
} KEEP_CLOCK;

typedef struct {
  KEEP_CLOCK    Clocks[MAX_KEEP_CLOCKS];
  UINTN         ClockCount;
  UINT32        Nodes[MAX_DISPLAY_NODES];       // phandles, or 0 for a path
  CONST CHAR8   *Paths[MAX_DISPLAY_NODES];
  UINTN         NodeCount;
  UINT32        PdPhandle;                      // power controller
  UINT32        PdIndex;
} FORCE_GOP_STATE;

STATIC
UINT32
FdtGetU32Prop (
  IN CONST VOID   *Fdt,
  IN INT32        Node,
  IN CONST CHAR8  *Name,
  IN UINT32       Default
  )
{
  CONST UINT32  *Cell;
  INT32         Length;

  Cell = FdtGetProp (Fdt, Node, Name, &Length);
  if ((Cell == NULL) || (Length < (INT32)sizeof (UINT32))) {
    return Default;
  }

  return Fdt32ToCpu (*Cell);
}

STATIC
BOOLEAN
FdtNodeIsEnabled (
  IN CONST VOID  *Fdt,
  IN INT32       Node
  )
{
  CONST CHAR8  *Status;
  INT32        Length;

  Status = FdtGetProp (Fdt, Node, "status", &Length);
  if ((Status == NULL) || (Length <= 0)) {
    return TRUE;
  }

  return (AsciiStrCmp (Status, "okay") == 0) || (AsciiStrCmp (Status, "ok") == 0);
}

/**
  Every clock in Node's "clocks", added to State->Clocks once.
**/
STATIC
VOID
ForceGopCollectClocks (
  IN     CONST VOID       *Fdt,
  IN     INT32            Node,
  IN OUT FORCE_GOP_STATE  *State
  )
{
  CONST UINT32  *Cells;
  INT32         Length;
  UINTN         Count;
  UINTN         Index;
  UINTN         Seen;
  KEEP_CLOCK    Clock;
  INT32         Provider;

  Cells = FdtGetProp (Fdt, Node, "clocks", &Length);
  if ((Cells == NULL) || (Length <= 0)) {
    return;
  }

  Count = (UINTN)Length / sizeof (UINT32);
  Index = 0;
  while (Index < Count) {
    ZeroMem (&Clock, sizeof (Clock));
    Clock.Phandle = Fdt32ToCpu (Cells[Index]);
    Provider      = FdtNodeOffsetByPhandle (Fdt, Clock.Phandle);
    if (Provider < 0) {
      return;
    }

    Clock.Cells = FdtGetU32Prop (Fdt, Provider, "#clock-cells", 0);
    if ((Clock.Cells > ARRAY_SIZE (Clock.Args)) || (Index + 1 + Clock.Cells > Count)) {
      return;
    }

    CopyMem (Clock.Args, &Cells[Index + 1], Clock.Cells * sizeof (UINT32));
    for (Seen = 0; Seen < Clock.Cells; Seen++) {
      Clock.Args[Seen] = Fdt32ToCpu (Clock.Args[Seen]);
    }

    Index += 1 + Clock.Cells;

    for (Seen = 0; Seen < State->ClockCount; Seen++) {
      if (CompareMem (&State->Clocks[Seen], &Clock, sizeof (Clock)) == 0) {
        break;
      }
    }

    if ((Seen == State->ClockCount) && (State->ClockCount < MAX_KEEP_CLOCKS)) {
      State->Clocks[State->ClockCount++] = Clock;
    }
  }
}

STATIC
VOID
ForceGopAddNode (
  IN     CONST VOID       *Fdt,
  IN     INT32            Node,
  IN OUT FORCE_GOP_STATE  *State
  )
{
  UINT32  Phandle;
  UINTN   Index;

  Phandle = FdtGetPhandle (Fdt, Node);
  if (Phandle == 0) {
    return;
  }

  for (Index = 0; Index < State->NodeCount; Index++) {
    if (State->Nodes[Index] == Phandle) {
      return;
    }
  }

  if (State->NodeCount < MAX_DISPLAY_NODES) {
    State->Nodes[State->NodeCount] = Phandle;
    State->Paths[State->NodeCount] = NULL;
    State->NodeCount++;
    ForceGopCollectClocks (Fdt, Node, State);
  }
}

/**
  Find the display nodes, their clocks and their power domain. Nothing is
  written yet: offsets are only good until the first write.
**/
STATIC
VOID
ForceGopCollect (
  IN  CONST VOID       *Fdt,
  OUT FORCE_GOP_STATE  *State
  )
{
  UINTN         Compat;
  UINTN         Link;
  INT32         Node;
  INT32         Target;
  INT32         Length;
  CONST UINT32  *Cells;
  UINTN         Index;
  UINTN         First;

  ZeroMem (State, sizeof (*State));

  //
  // Nodes without a phandle (display-subsystem in the mainline tree) are
  // found again by compatible when they are disabled; collect their
  // clocks here all the same.
  //
  for (Compat = 0; Compat < ARRAY_SIZE (mDisplayCompatibles); Compat++) {
    for (Node = FdtNodeOffsetByCompatible (Fdt, -1, mDisplayCompatibles[Compat]);
         Node >= 0;
         Node = FdtNodeOffsetByCompatible (Fdt, Node, mDisplayCompatibles[Compat]))
    {
      First = State->NodeCount;
      ForceGopAddNode (Fdt, Node, State);
      if (State->NodeCount == First) {
        ForceGopCollectClocks (Fdt, Node, State);
      }

      for (Link = 0; Link < ARRAY_SIZE (mDisplayLinks); Link++) {
        Cells = FdtGetProp (Fdt, Node, mDisplayLinks[Link][0], &Length);
        if ((Cells == NULL) || (Length < (INT32)sizeof (UINT32))) {
          continue;
        }

        // <phandle args...>, as many args as the target's #*-cells
        Index = 0;
        while (Index < (UINTN)Length / sizeof (UINT32)) {
          Target = FdtNodeOffsetByPhandle (Fdt, Fdt32ToCpu (Cells[Index]));
          if (Target < 0) {
            break;
          }

          ForceGopAddNode (Fdt, Target, State);
          Index += 1 + FdtGetU32Prop (Fdt, Target, mDisplayLinks[Link][1], 0);
        }
      }

      //
      // The power domain of the VOP, <&power RK3568_PD_VO>, and the
      // domain node's own clocks.
      //
      if ((State->PdPhandle == 0) && (Compat <= 1)) {
        Cells = FdtGetProp (Fdt, Node, "power-domains", &Length);
        if ((Cells != NULL) && (Length == 2 * sizeof (UINT32))) {
          State->PdPhandle = Fdt32ToCpu (Cells[0]);
          State->PdIndex   = Fdt32ToCpu (Cells[1]);
        }
      }
    }
  }

  if (State->PdPhandle != 0) {
    Target = FdtNodeOffsetByPhandle (Fdt, State->PdPhandle);
    if (Target >= 0) {
      FdtForEachSubnode (Node, Fdt, Target) {
        if (FdtGetU32Prop (Fdt, Node, "reg", MAX_UINT32) == State->PdIndex) {
          ForceGopCollectClocks (Fdt, Node, State);
          break;
        }
      }
    }
  }

  //
  // HDMI audio: its codec is the HDMI controller disabled here, so the
  // card can never bind. By path: it has no phandle.
  //
  if ((FdtPathOffset (Fdt, "/hdmi-sound") >= 0) && (State->NodeCount < MAX_DISPLAY_NODES)) {
    State->Nodes[State->NodeCount] = 0;
    State->Paths[State->NodeCount] = "/hdmi-sound";
    State->NodeCount++;
  }
}

/**
  Is any enabled node left that uses power domain <Phandle Index>?
**/
STATIC
BOOLEAN
ForceGopPdHasUsers (
  IN CONST VOID  *Fdt,
  IN UINT32      Phandle,
  IN UINT32      Index
  )
{
  INT32         Node;
  INT32         Depth;
  INT32         Length;
  CONST UINT32  *Cells;
  UINTN         Cell;

  Depth = 0;
  for (Node = FdtNextNode (Fdt, -1, &Depth); Node >= 0; Node = FdtNextNode (Fdt, Node, &Depth)) {
    Cells = FdtGetProp (Fdt, Node, "power-domains", &Length);
    if ((Cells == NULL) || (Length < 2 * (INT32)sizeof (UINT32)) || !FdtNodeIsEnabled (Fdt, Node)) {
      continue;
    }

    for (Cell = 0; Cell + 1 < (UINTN)Length / sizeof (UINT32); Cell += 2) {
      if ((Fdt32ToCpu (Cells[Cell]) == Phandle) && (Fdt32ToCpu (Cells[Cell + 1]) == Index)) {
        return TRUE;
      }
    }
  }

  return FALSE;
}

STATIC
INT32
FdtSetStatus (
  IN VOID         *Fdt,
  IN INT32        Node,
  IN CONST CHAR8  *Status
  )
{
  return FdtSetPropString (Fdt, Node, "status", Status);
}

/**
  The GOP of the display device (not ConSplitter's), with a framebuffer.
**/
STATIC
EFI_GRAPHICS_OUTPUT_PROTOCOL *
ForceGopFindGop (
  VOID
  )
{
  EFI_STATUS                    Status;
  EFI_HANDLE                    *Handles;
  UINTN                         HandleCount;
  UINTN                         Index;
  EFI_GRAPHICS_OUTPUT_PROTOCOL  *Gop;
  EFI_GRAPHICS_OUTPUT_PROTOCOL  *Found;

  Found  = NULL;
  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiGraphicsOutputProtocolGuid, NULL, &HandleCount, &Handles);
  if (EFI_ERROR (Status)) {
    return NULL;
  }

  for (Index = 0; Index < HandleCount; Index++) {
    if (DevicePathFromHandle (Handles[Index]) == NULL) {
      continue;
    }

    Status = gBS->HandleProtocol (Handles[Index], &gEfiGraphicsOutputProtocolGuid, (VOID **)&Gop);
    if (EFI_ERROR (Status) || (Gop->Mode == NULL) || (Gop->Mode->Info == NULL) ||
        (Gop->Mode->FrameBufferBase == 0))
    {
      continue;
    }

    Found = Gop;
    break;
  }

  FreePool (Handles);
  return Found;
}

/**
  Where the buffer the VOP scans out is.  DisplayDxe names it when it
  drives the DSI panel (PcdDisplayScanoutBase): on a portrait panel the
  GOP's current mode may be the turned 800 x 480 picture, a copy in memory
  that nothing turns onto the panel after ExitBootServices, so the GOP's
  FrameBufferBase is not the one to describe.  Otherwise the GOP's.
**/
STATIC
EFI_PHYSICAL_ADDRESS
ForceGopScanoutBase (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL  *Gop
  )
{
  if (PcdGet64 (PcdDisplayScanoutBase) != 0) {
    return PcdGet64 (PcdDisplayScanoutBase);
  }

  return Gop->Mode->FrameBufferBase;
}

/**
  Add /chosen/framebuffer@<base> for the buffer the VOP scans out.

  On the DSI panel that is the panel's own buffer in its native scan
  (PcdDisplayScanout*, 480 x 800 on the TaishanPi 1M), whatever mode the
  GOP is in.  A GOP that is Blt only and reports the dimensions swapped
  (older DisplayDxe) is described the same way.

  @retval TRUE   The node is there (added now or before).
  @retval FALSE  No usable GOP, or the tree has no room.
**/
STATIC
BOOLEAN
ForceGopAddSimpleFramebuffer (
  IN VOID                          *Fdt,
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL  *Gop
  )
{
  EFI_GRAPHICS_OUTPUT_MODE_INFORMATION  *Info;
  UINT32                                Width;
  UINT32                                Height;
  UINT32                                Stride;
  UINT64                                Base;
  UINT64                                Size;
  UINT32                                Cells[4];
  UINT32                                Value;
  CHAR8                                 Name[40];
  CONST CHAR8                           *Format;
  INT32                                 Chosen;
  INT32                                 Node;
  INT32                                 Ret;

  Info = Gop->Mode->Info;
  if (PcdGet64 (PcdDisplayScanoutBase) != 0) {
    Width  = PcdGet32 (PcdDisplayScanoutWidth);
    Height = PcdGet32 (PcdDisplayScanoutHeight);
    Stride = Width * 4;
  } else switch (Info->PixelFormat) {
    case PixelBlueGreenRedReserved8BitPerColor:
    case PixelRedGreenBlueReserved8BitPerColor:
      Width  = Info->HorizontalResolution;
      Height = Info->VerticalResolution;
      Stride = Info->PixelsPerScanLine * 4;
      break;
    case PixelBltOnly:
      // Turned on its side: the buffer is the native scan, the other way up.
      Width  = Info->VerticalResolution;
      Height = Info->HorizontalResolution;
      Stride = Width * 4;
      break;
    default:
      return FALSE;
  }

  //
  // Memory order B, G, R, X: a little-endian x8r8g8b8 word, which is what
  // the VOP's ARGB8888 window reads.
  //
  Format = ((PcdGet64 (PcdDisplayScanoutBase) == 0) &&
            (Info->PixelFormat == PixelRedGreenBlueReserved8BitPerColor)) ? "x8b8g8r8" : "x8r8g8b8";
  Base   = ForceGopScanoutBase (Gop);
  Size   = (UINT64)Stride * Height;

  Chosen = FdtPathOffset (Fdt, "/chosen");
  if (Chosen < 0) {
    Chosen = FdtAddSubnode (Fdt, 0, "chosen");
    if (Chosen < 0) {
      return FALSE;
    }
  }

  AsciiSPrint (Name, sizeof (Name), "framebuffer@%lx", Base);
  if (FdtSubnodeOffset (Fdt, Chosen, Name) >= 0) {
    return TRUE;
  }

  //
  // The node has a reg, so /chosen needs cells and an empty ranges to make
  // it an address in the root's 2/2 space.
  //
  Value = CpuToFdt32 (2);
  Ret   = FdtSetProp (Fdt, Chosen, "#address-cells", &Value, sizeof (Value));
  if (Ret >= 0) {
    Ret = FdtSetProp (Fdt, Chosen, "#size-cells", &Value, sizeof (Value));
  }

  if (Ret >= 0) {
    Ret = FdtSetPropEmpty (Fdt, Chosen, "ranges");
  }

  if (Ret < 0) {
    DEBUG ((DEBUG_ERROR, "FdtDxe: simple-framebuffer: /chosen: %a\n", FdtStrerror (Ret)));
    return FALSE;
  }

  Chosen = FdtPathOffset (Fdt, "/chosen");
  Node   = FdtAddSubnode (Fdt, Chosen, Name);
  if (Node < 0) {
    DEBUG ((DEBUG_ERROR, "FdtDxe: simple-framebuffer: add node: %a\n", FdtStrerror (Node)));
    return FALSE;
  }

  Cells[0] = CpuToFdt32 ((UINT32)(Base >> 32));
  Cells[1] = CpuToFdt32 ((UINT32)Base);
  Cells[2] = CpuToFdt32 ((UINT32)(Size >> 32));
  Cells[3] = CpuToFdt32 ((UINT32)Size);

  Ret = FdtSetPropString (Fdt, Node, "compatible", "simple-framebuffer");
  if (Ret >= 0) {
    Ret = FdtSetProp (Fdt, Node, "reg", Cells, sizeof (Cells));
  }

  if (Ret >= 0) {
    Value = CpuToFdt32 (Width);
    Ret   = FdtSetProp (Fdt, Node, "width", &Value, sizeof (Value));
  }

  if (Ret >= 0) {
    Value = CpuToFdt32 (Height);
    Ret   = FdtSetProp (Fdt, Node, "height", &Value, sizeof (Value));
  }

  if (Ret >= 0) {
    Value = CpuToFdt32 (Stride);
    Ret   = FdtSetProp (Fdt, Node, "stride", &Value, sizeof (Value));
  }

  if (Ret >= 0) {
    Ret = FdtSetPropString (Fdt, Node, "format", (CHAR8 *)Format);
  }

  if (Ret >= 0) {
    Ret = FdtSetPropString (Fdt, Node, "status", "okay");
  }

  if (Ret < 0) {
    DEBUG ((DEBUG_ERROR, "FdtDxe: simple-framebuffer: properties: %a\n", FdtStrerror (Ret)));
    FdtDelNode (Fdt, FdtSubnodeOffset (Fdt, FdtPathOffset (Fdt, "/chosen"), Name));
    return FALSE;
  }

  DEBUG ((
    DEBUG_INFO,
    "FdtDxe: simple-framebuffer %ux%u stride %u %a at 0x%lx\n",
    Width,
    Height,
    Stride,
    Format,
    Base
    ));
  return TRUE;
}

STATIC
VOID
FdtFixupForceGop (
  IN VOID  *Fdt
  )
{
  EFI_GRAPHICS_OUTPUT_PROTOCOL  *Gop;
  FORCE_GOP_STATE               *State;
  UINTN                         Index;
  UINTN                         Compat;
  INT32                         Node;
  INT32                         Root;
  INT32                         Ret;
  CHAR8                         NodeName[48];
  UINT32                        Clock[3];
  KEEP_CLOCK                    *Keep;

  if (PcdGet8 (PcdFdtForceGop) == FDT_FORCE_GOP_OFF) {
    return;
  }

  //
  // Auto: only when the firmware drives the DSI screen, which no kernel
  // driver of the board's tree takes over by itself.
  //
  if ((PcdGet8 (PcdFdtForceGop) == FDT_FORCE_GOP_AUTO_DSI) && (PcdGet64 (PcdDisplayScanoutBase) == 0)) {
    DEBUG ((DEBUG_INFO, "FdtDxe: force GOP (auto): the DSI screen is not in use, device tree left as it is\n"));
    return;
  }

  //
  // Nothing on the screen, nothing to keep: the display nodes are left
  // for the OS's drivers.
  //
  Gop = ForceGopFindGop ();
  if (Gop == NULL) {
    DEBUG ((DEBUG_INFO, "FdtDxe: force GOP: no display, device tree left as it is\n"));
    return;
  }

  Node = FdtPathOffset (Fdt, "/chosen");
  if (Node >= 0) {
    AsciiSPrint (NodeName, sizeof (NodeName), "framebuffer@%lx", ForceGopScanoutBase (Gop));
    if (FdtSubnodeOffset (Fdt, Node, NodeName) >= 0) {
      return;   // done before
    }
  }

  State = AllocatePool (sizeof (*State));
  if (State == NULL) {
    return;
  }

  ForceGopCollect (Fdt, State);

  if (!ForceGopAddSimpleFramebuffer (Fdt, Gop)) {
    FreePool (State);
    return;
  }

  //
  // Disable the display nodes.
  //
  for (Index = 0; Index < State->NodeCount; Index++) {
    if (State->Paths[Index] != NULL) {
      Node = FdtPathOffset (Fdt, State->Paths[Index]);
    } else {
      Node = FdtNodeOffsetByPhandle (Fdt, State->Nodes[Index]);
    }

    if (Node >= 0) {
      FdtSetStatus (Fdt, Node, "disabled");
    }
  }

  // The ones without a phandle
  for (Compat = 0; Compat < ARRAY_SIZE (mDisplayCompatibles); Compat++) {
    for (Node = FdtNodeOffsetByCompatible (Fdt, -1, mDisplayCompatibles[Compat]);
         Node >= 0;
         Node = FdtNodeOffsetByCompatible (Fdt, Node, mDisplayCompatibles[Compat]))
    {
      if (FdtNodeIsEnabled (Fdt, Node)) {
        FdtSetStatus (Fdt, Node, "disabled");
      }
    }
  }

  //
  // The power domain, unless something left enabled still uses it.
  //
  if (State->PdPhandle != 0) {
    if (ForceGopPdHasUsers (Fdt, State->PdPhandle, State->PdIndex)) {
      DEBUG ((DEBUG_WARN, "FdtDxe: force GOP: power domain %u still in use, left registered\n", State->PdIndex));
    } else {
      Root = FdtNodeOffsetByPhandle (Fdt, State->PdPhandle);
      if (Root >= 0) {
        FdtForEachSubnode (Node, Fdt, Root) {
          if (FdtGetU32Prop (Fdt, Node, "reg", MAX_UINT32) == State->PdIndex) {
            FdtSetStatus (Fdt, Node, "disabled");
            break;
          }
        }
      }
    }
  }

  //
  // The clocks.
  //
  for (Index = 0; Index < State->ClockCount; Index++) {
    Keep = &State->Clocks[Index];
    if (Keep->Cells == 0) {
      AsciiSPrint (NodeName, sizeof (NodeName), "uefi-gop-clk-%x-keep-alive", Keep->Phandle);
    } else {
      AsciiSPrint (NodeName, sizeof (NodeName), "uefi-gop-clk-%x-%u-keep-alive", Keep->Phandle, Keep->Args[0]);
    }

    Root = FdtPathOffset (Fdt, "/");
    if (FdtSubnodeOffset (Fdt, Root, NodeName) >= 0) {
      continue;
    }

    Node = FdtAddSubnode (Fdt, Root, NodeName);
    if (Node < 0) {
      DEBUG ((DEBUG_ERROR, "FdtDxe: force GOP: %a: %a\n", NodeName, FdtStrerror (Node)));
      break;
    }

    Clock[0] = CpuToFdt32 (Keep->Phandle);
    Clock[1] = CpuToFdt32 (Keep->Args[0]);
    Clock[2] = CpuToFdt32 (Keep->Args[1]);

    Ret = FdtSetPropString (Fdt, Node, "compatible", "regulator-fixed-clock");
    if (Ret >= 0) {
      Ret = FdtSetPropString (Fdt, Node, "regulator-name", NodeName);
    }

    if (Ret >= 0) {
      Ret = FdtSetPropEmpty (Fdt, Node, "regulator-always-on");
    }

    if (Ret >= 0) {
      Ret = FdtSetProp (Fdt, Node, "clocks", Clock, (1 + Keep->Cells) * sizeof (UINT32));
    }

    if (Ret < 0) {
      DEBUG ((DEBUG_ERROR, "FdtDxe: force GOP: %a: %a\n", NodeName, FdtStrerror (Ret)));
      break;
    }
  }

  //
  // Also hand the clocks to the simple-framebuffer node itself. Linux's
  // simplefb and simpledrm take every clock listed there and keep it on,
  // and they are built in, so they hold the clocks before
  // "clk: Disabling unused clocks". Board test 2026-12-11: with only the
  // regulator-fixed-clock nodes, a Debian 6.12 kernel still turned off
  // aclk_vop, hclk_vop, dclk_vop1, pclk_dsitx_1 and pclk_mipidsiphy1, and
  // the picture shifted sideways and changed colour.
  //
  if (State->ClockCount > 0) {
    UINT32  *List;
    UINTN   Cells;

    List = AllocatePool (State->ClockCount * 3 * sizeof (UINT32));
    if (List != NULL) {
      Cells = 0;
      for (Index = 0; Index < State->ClockCount; Index++) {
        Keep          = &State->Clocks[Index];
        List[Cells++] = CpuToFdt32 (Keep->Phandle);
        if (Keep->Cells > 0) {
          List[Cells++] = CpuToFdt32 (Keep->Args[0]);
        }

        if (Keep->Cells > 1) {
          List[Cells++] = CpuToFdt32 (Keep->Args[1]);
        }
      }

      Node = FdtPathOffset (Fdt, "/chosen");
      if (Node >= 0) {
        AsciiSPrint (NodeName, sizeof (NodeName), "framebuffer@%lx", ForceGopScanoutBase (Gop));
        Node = FdtSubnodeOffset (Fdt, Node, NodeName);
      }

      if (Node >= 0) {
        Ret = FdtSetProp (Fdt, Node, "clocks", List, (UINT32)(Cells * sizeof (UINT32)));
        if (Ret < 0) {
          DEBUG ((DEBUG_ERROR, "FdtDxe: force GOP: framebuffer clocks: %a\n", FdtStrerror (Ret)));
        }
      }

      FreePool (List);
    }
  }

  DEBUG ((
    DEBUG_INFO,
    "FdtDxe: force GOP: %u display nodes disabled, %u clocks kept on\n",
    State->NodeCount,
    State->ClockCount
    ));

  FreePool (State);
}

/*
 * ---------------------------------------------------------------------
 * The DSI screen's touch controller
 * ---------------------------------------------------------------------
 */

STATIC
INT32
FdtSetPropU32 (
  IN VOID         *Fdt,
  IN INT32        Node,
  IN CONST CHAR8  *Name,
  IN UINT32       Value
  )
{
  UINT32  Cell;

  Cell = CpuToFdt32 (Value);
  return FdtSetProp (Fdt, Node, Name, &Cell, sizeof (Cell));
}

/**
  The phandle of Node, given one if it has none.
**/
STATIC
UINT32
FdtTouchPhandle (
  IN VOID   *Fdt,
  IN INT32  Node
  )
{
  UINT32  Phandle;

  Phandle = FdtGetPhandle (Fdt, Node);
  if (Phandle != 0) {
    return Phandle;
  }

  if (FdtFindMaxPhandle (Fdt, &Phandle) != 0) {
    return 0;
  }

  Phandle++;
  if (FdtSetPropU32 (Fdt, Node, "phandle", Phandle) < 0) {
    return 0;
  }

  return Phandle;
}

/**
  The GPIO controller of a bank: its alias gpio<n>, else /pinctrl/gpio@<base>.
**/
STATIC
INT32
FdtTouchGpioNode (
  IN CONST VOID  *Fdt,
  IN UINT8       Bank
  )
{
  CHAR8  Path[32];
  INT32  Node;

  AsciiSPrint (Path, sizeof (Path), "gpio%u", Bank);
  Node = FdtPathOffset (Fdt, Path);
  if (Node >= 0) {
    return Node;
  }

  AsciiSPrint (Path, sizeof (Path), "/pinctrl/gpio@%x", (UINT32)GPIO_BASE (Bank));
  return FdtPathOffset (Fdt, Path);
}

/**
  A pin group setting Bank/Pin to GPIO with the pin config PcfgPhandle:
  one the tree has already, or a new one under /pinctrl/uefi-dsi-touch.

  @return Its phandle, 0 if there is none and none could be added.
**/
STATIC
UINT32
FdtTouchPinGroup (
  IN VOID         *Fdt,
  IN UINT8        Bank,
  IN UINT8        Pin,
  IN UINT32       PcfgPhandle,
  IN CONST CHAR8  *Name
  )
{
  INT32         Pinctrl;
  INT32         Function;
  INT32         Group;
  INT32         Length;
  CONST UINT32  *Pins;
  UINT32        Cells[4];

  Pinctrl = FdtParentOffset (Fdt, FdtTouchGpioNode (Fdt, Bank));
  if (Pinctrl < 0) {
    return 0;
  }

  //
  // rockchip,pins = <bank pin function &pcfg>, under /pinctrl/<function>/
  //
  FdtForEachSubnode (Function, Fdt, Pinctrl) {
    FdtForEachSubnode (Group, Fdt, Function) {
      Pins = FdtGetProp (Fdt, Group, "rockchip,pins", &Length);
      if ((Pins != NULL) && (Length == 4 * sizeof (UINT32)) &&
          (Fdt32ToCpu (Pins[0]) == Bank) && (Fdt32ToCpu (Pins[1]) == Pin) &&
          (Fdt32ToCpu (Pins[2]) == 0) && (Fdt32ToCpu (Pins[3]) == PcfgPhandle))
      {
        return FdtTouchPhandle (Fdt, Group);
      }
    }
  }

  Function = FdtSubnodeOffset (Fdt, Pinctrl, "uefi-dsi-touch");
  if (Function < 0) {
    Function = FdtAddSubnode (Fdt, Pinctrl, "uefi-dsi-touch");
    if (Function < 0) {
      return 0;
    }
  }

  Group = FdtAddSubnode (Fdt, Function, Name);
  if (Group < 0) {
    return 0;
  }

  Cells[0] = CpuToFdt32 (Bank);
  Cells[1] = CpuToFdt32 (Pin);
  Cells[2] = 0;
  Cells[3] = CpuToFdt32 (PcfgPhandle);
  if (FdtSetProp (Fdt, Group, "rockchip,pins", Cells, sizeof (Cells)) < 0) {
    return 0;
  }

  return FdtTouchPhandle (Fdt, Group);
}

/**
  The phandle of /pinctrl/<Name> (pcfg-pull-up, pcfg-pull-none), 0 if none.
**/
STATIC
UINT32
FdtTouchPcfg (
  IN VOID         *Fdt,
  IN UINT8        Bank,
  IN CONST CHAR8  *Name
  )
{
  INT32  Pinctrl;
  INT32  Node;

  Pinctrl = FdtParentOffset (Fdt, FdtTouchGpioNode (Fdt, Bank));
  if (Pinctrl < 0) {
    return 0;
  }

  Node = FdtSubnodeOffset (Fdt, Pinctrl, Name);
  if (Node < 0) {
    return 0;
  }

  return FdtTouchPhandle (Fdt, Node);
}

/**
  Touch Screen in the OS: with the DSI screen in use, its touch controller
  under its I2C bus, unless the tree has a device at that address already
  (a DTB override that describes the screen, or a second run).

  The firmware's DTB has no __symbols__, so the GPIO controllers, the pin
  configs and the bus are found by alias and path; pin groups the tree
  has already for the same pins are reused.
**/
STATIC
VOID
FdtFixupDsiTouch (
  IN VOID  *Fdt
  )
{
  DSI_PANEL_TOUCH_INFO  Touch;
  CHAR8                 Path[48];
  INT32                 Bus;
  INT32                 Node;
  INT32                 Ret;
  UINT32                IrqCtl;
  UINT32                ResetCtl;
  UINT32                PinGroups[2];
  UINTN                 PinGroupCount;
  UINT32                Pcfg;
  UINT32                Cells[3];

  if (PcdGet8 (PcdFdtDsiTouch) == FDT_DSI_TOUCH_OFF) {
    return;
  }

  if (PcdGet64 (PcdDisplayScanoutBase) == 0) {
    DEBUG ((DEBUG_INFO, "FdtDxe: DSI touch: the DSI screen is not in use\n"));
    return;
  }

  if (EFI_ERROR (DsiPanelGetTouchInfo (&Touch))) {
    return;
  }

  AsciiSPrint (Path, sizeof (Path), "i2c%u", Touch.I2cBus);
  Bus = FdtPathOffset (Fdt, Path);
  if (Bus < 0) {
    AsciiSPrint (Path, sizeof (Path), "/i2c@%x", (UINT32)I2C_BASE (Touch.I2cBus));
    Bus = FdtPathOffset (Fdt, Path);
  }

  if (Bus < 0) {
    DEBUG ((DEBUG_WARN, "FdtDxe: DSI touch: no node for I2C%u\n", Touch.I2cBus));
    return;
  }

  FdtForEachSubnode (Node, Fdt, Bus) {
    if (FdtGetU32Prop (Fdt, Node, "reg", MAX_UINT32) == Touch.Address) {
      DEBUG ((
        DEBUG_INFO,
        "FdtDxe: DSI touch: I2C%u 0x%02x is in the tree already (%a), left as it is\n",
        Touch.I2cBus,
        Touch.Address,
        FdtGetName (Fdt, Node, NULL)
        ));
      return;
    }
  }

  //
  // Phandles first: giving a node one moves the others.
  //
  IrqCtl = 0;
  Node   = FdtTouchGpioNode (Fdt, Touch.IrqBank);
  if (Node >= 0) {
    IrqCtl = FdtTouchPhandle (Fdt, Node);
  }

  ResetCtl = 0;
  if (Touch.ResetBank != DSI_PANEL_TOUCH_NO_GPIO) {
    Node = FdtTouchGpioNode (Fdt, Touch.ResetBank);
    if (Node >= 0) {
      ResetCtl = FdtTouchPhandle (Fdt, Node);
    }
  }

  if ((IrqCtl == 0) || ((Touch.ResetBank != DSI_PANEL_TOUCH_NO_GPIO) && (ResetCtl == 0))) {
    DEBUG ((DEBUG_WARN, "FdtDxe: DSI touch: no GPIO controller for its pins\n"));
    return;
  }

  //
  // Pin groups, when the tree has the pin configs; without them the GPIO
  // driver still muxes the pins, the pulls stay as the firmware left them.
  //
  PinGroupCount = 0;
  Pcfg          = FdtTouchPcfg (Fdt, Touch.IrqBank, Touch.IrqPullUp ? "pcfg-pull-up" : "pcfg-pull-none");
  if (Pcfg != 0) {
    PinGroups[PinGroupCount] = FdtTouchPinGroup (Fdt, Touch.IrqBank, Touch.IrqPin, Pcfg, "touch-int");
    if (PinGroups[PinGroupCount] != 0) {
      PinGroupCount++;
    }
  }

  if (Touch.ResetBank != DSI_PANEL_TOUCH_NO_GPIO) {
    Pcfg = FdtTouchPcfg (Fdt, Touch.ResetBank, "pcfg-pull-none");
    if (Pcfg != 0) {
      PinGroups[PinGroupCount] = FdtTouchPinGroup (Fdt, Touch.ResetBank, Touch.ResetPin, Pcfg, "touch-rst");
      if (PinGroups[PinGroupCount] != 0) {
        PinGroupCount++;
      }
    }
  }

  //
  // The bus. Offsets moved: look it up again.
  //
  Bus = FdtPathOffset (Fdt, Path);
  if (Bus < 0) {
    return;
  }

  Node = -1;
  Ret  = FdtSetPropString (Fdt, Bus, "status", "okay");
  if ((Ret >= 0) && (Touch.I2cHz != 0)) {
    Ret = FdtSetPropU32 (Fdt, Bus, "clock-frequency", Touch.I2cHz);
  }

  if (Ret >= 0) {
    AsciiSPrint (Path, sizeof (Path), "touchscreen@%x", Touch.Address);
    Node = FdtAddSubnode (Fdt, Bus, Path);
    Ret  = Node;
  }

  if (Ret >= 0) {
    Ret = FdtSetPropString (Fdt, Node, "compatible", Touch.Compatible);
  }

  if (Ret >= 0) {
    Ret = FdtSetPropU32 (Fdt, Node, "reg", Touch.Address);
  }

  //
  // interrupt-parent and interrupts, as the overlays for this screen have
  // them, so that one applied over this node changes nothing.
  //
  if (Ret >= 0) {
    Ret = FdtSetPropU32 (Fdt, Node, "interrupt-parent", IrqCtl);
  }

  if (Ret >= 0) {
    Cells[0] = CpuToFdt32 (Touch.IrqPin);
    Cells[1] = CpuToFdt32 (Touch.IrqType);
    Ret      = FdtSetProp (Fdt, Node, "interrupts", Cells, 2 * sizeof (UINT32));
  }

  if ((Ret >= 0) && (Touch.ResetBank != DSI_PANEL_TOUCH_NO_GPIO)) {
    Cells[0] = CpuToFdt32 (ResetCtl);
    Cells[1] = CpuToFdt32 (Touch.ResetPin);
    Cells[2] = CpuToFdt32 (Touch.ResetActiveLow ? 1 : 0);   // GPIO_ACTIVE_LOW
    Ret      = FdtSetProp (Fdt, Node, "reset-gpios", Cells, 3 * sizeof (UINT32));
  }

  if ((Ret >= 0) && (PinGroupCount > 0)) {
    Ret = FdtSetPropString (Fdt, Node, "pinctrl-names", "default");
    if (Ret >= 0) {
      Cells[0] = CpuToFdt32 (PinGroups[0]);
      Cells[1] = CpuToFdt32 (PinGroups[1]);
      Ret      = FdtSetProp (Fdt, Node, "pinctrl-0", Cells, PinGroupCount * sizeof (UINT32));
    }
  }

  if (Ret >= 0) {
    Ret = FdtSetPropU32 (Fdt, Node, "touchscreen-size-x", Touch.SizeX);
  }

  if (Ret >= 0) {
    Ret = FdtSetPropU32 (Fdt, Node, "touchscreen-size-y", Touch.SizeY);
  }

  if ((Ret >= 0) && Touch.InvertedX) {
    Ret = FdtSetPropEmpty (Fdt, Node, "touchscreen-inverted-x");
  }

  if ((Ret >= 0) && Touch.InvertedY) {
    Ret = FdtSetPropEmpty (Fdt, Node, "touchscreen-inverted-y");
  }

  if ((Ret >= 0) && Touch.SwappedXY) {
    Ret = FdtSetPropEmpty (Fdt, Node, "touchscreen-swapped-x-y");
  }

  if (Ret < 0) {
    DEBUG ((DEBUG_ERROR, "FdtDxe: DSI touch: %a\n", FdtStrerror (Ret)));
    //
    // Half a node is worse than none.
    //
    if (Node >= 0) {
      FdtDelNode (Fdt, Node);
    }

    return;
  }

  DEBUG ((
    DEBUG_INFO,
    "FdtDxe: DSI touch: %a at I2C%u 0x%02x added, bus at %u Hz\n",
    Touch.Compatible,
    Touch.I2cBus,
    Touch.Address,
    Touch.I2cHz
    ));
}

/**
  The fix-ups, on a tree with room for them.  Any tree: the firmware's,
  an override from the boot disk, or one a loader brings
  (EFI_DT_FIXUP_PROTOCOL).  Nodes are found by path, alias and compatible,
  never by a phandle value or a label, and every fix-up leaves a tree that
  has it already as it is.
**/
STATIC
VOID
ApplyFdtFixupsInPlace (
  IN VOID  *Fdt
  )
{
  EFI_STATUS  Status;

  /*
   * These are all best-effort.
   */

  Status = CleanMemoryNodes (Fdt);
  if (EFI_ERROR (Status)) {
    Print (L"Failed to clean memory nodes: %r\n", Status);
  }

  Status = FixUartSpeed (Fdt);
  if (EFI_ERROR (Status)) {
    Print (L"Failed to fix UART speed: %r\n", Status);
  }

 #ifdef QUARTZ64
  Status = FixMultiPhy1Mode (Fdt);
  if (EFI_ERROR (Status)) {
    Print (L"Failed to fix MULTI-PHY1 mode: %r\n", Status);
  }

 #endif

  //
  // Needs the screen: a no-op when the firmware's own tree is fixed up
  // at start, before any GOP exists; NotifyReadyToBoot does it then.
  //
  FdtFixupForceGop (Fdt);
  FdtFixupDsiTouch (Fdt);
}

STATIC
EFI_STATUS
ApplyPlatformFdtFixups (
  IN OUT VOID  **Fdt
  )
{
  EFI_STATUS  Status;

  Status = FdtOpenIntoAlloc (Fdt, NULL, FdtTotalSize (*Fdt) + FDT_FIXUP_ROOM);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  ApplyFdtFixupsInPlace (*Fdt);
  return EFI_SUCCESS;
}

/*
 * ---------------------------------------------------------------------
 * DTB override and overlays, as on the RK3576/RK3588 firmware
 * ---------------------------------------------------------------------
 */

STATIC
INTN
StriCmp (
  IN CONST  CHAR16  *String1,
  IN CONST  CHAR16  *String2
  )
{
  while ((*String1 != L'\0') &&
         (CharToUpper (*String1) == CharToUpper (*String2)))
  {
    String1++;
    String2++;
  }

  return CharToUpper (*String1) - CharToUpper (*String2);
}

STATIC
BOOLEAN
StrEndsWith (
  IN CONST  CHAR16  *String,
  IN CONST  CHAR16  *Extension
  )
{
  UINTN  StringLength    = StrLen (String);
  UINTN  ExtensionLength = StrLen (Extension);

  if (StringLength < ExtensionLength) {
    return FALSE;
  }

  return StriCmp (String + StringLength - ExtensionLength, Extension) == 0;
}

STATIC
EFI_STATUS
ReadFdtFromFilePath (
  IN      EFI_FILE_PROTOCOL  *Root,
  IN      CHAR16             *Path,
  IN OUT  UINTN              *FileSize  OPTIONAL,
  OUT     VOID               **Fdt
  )
{
  EFI_STATUS         Status;
  EFI_FILE_PROTOCOL  *File;
  UINTN              FileBufferSize;
  UINTN              FileInfoSize;
  EFI_FILE_INFO      *FileInfo = NULL;
  INT32              Ret;

  *Fdt = NULL;

  Status = Root->Open (Root, &File, Path, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR (Status)) {
    DEBUG ((
      Status == EFI_NOT_FOUND ? DEBUG_VERBOSE : DEBUG_ERROR,
      "FdtDxe: Couldn't open '%s'. Status=%r\n",
      Path,
      Status
      ));
    return Status;
  }

  if (FileSize == NULL) {
    FileInfoSize = 0;
    Status       = File->GetInfo (File, &gEfiFileInfoGuid, &FileInfoSize, NULL);
    if (EFI_ERROR (Status) && (FileInfoSize == 0)) {
      goto Exit;
    }

    FileInfo = AllocatePool (FileInfoSize);
    if (FileInfo == NULL) {
      Status = EFI_OUT_OF_RESOURCES;
      goto Exit;
    }

    Status = File->GetInfo (File, &gEfiFileInfoGuid, &FileInfoSize, FileInfo);
    if (EFI_ERROR (Status)) {
      goto Exit;
    }

    FileBufferSize = FileInfo->FileSize;
  } else {
    FileBufferSize = *FileSize;
  }

  if (FileBufferSize < sizeof (FDT_HEADER)) {
    Status = EFI_LOAD_ERROR;
    goto Exit;
  }

  *Fdt = AllocatePool (FileBufferSize);
  if (*Fdt == NULL) {
    Status = EFI_OUT_OF_RESOURCES;
    goto Exit;
  }

  Status = File->Read (File, &FileBufferSize, *Fdt);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "FdtDxe: Failed to read '%s'. Status=%r\n", Path, Status));
    goto Exit;
  }

  Ret = FdtCheckHeader (*Fdt);
  if ((Ret != 0) || (FdtTotalSize (*Fdt) > FileBufferSize)) {
    DEBUG ((DEBUG_ERROR, "FdtDxe: '%s' is not a valid FDT. Ret=%a\n", Path, FdtStrerror (Ret)));
    Status = EFI_LOAD_ERROR;
    goto Exit;
  }

Exit:
  Root->Close (File);
  if (FileInfo != NULL) {
    FreePool (FileInfo);
  }

  if (EFI_ERROR (Status) && (*Fdt != NULL)) {
    FreePool (*Fdt);
    *Fdt = NULL;
  }

  return Status;
}

STATIC
EFI_STATUS
InstallOverlaysFromDirectoryPath (
  IN      EFI_FILE_PROTOCOL  *Root,
  IN      CHAR16             *Path,
  IN OUT  VOID               **Fdt,
  IN OUT  UINTN              *OverlaysCount
  )
{
  EFI_STATUS         Status;
  EFI_FILE_PROTOCOL  *Dir;
  UINTN              DirEntryInfoSize;
  UINTN              CurrentInfoSize;
  EFI_FILE_INFO      *DirEntryInfo;
  VOID               *FdtOverlay;
  INT32              Ret;

  Status = Root->Open (Root, &Dir, Path, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR (Status)) {
    DEBUG ((
      Status == EFI_NOT_FOUND ? DEBUG_VERBOSE : DEBUG_ERROR,
      "FdtDxe: Couldn't open directory '%s'. Status=%r\n",
      Path,
      Status
      ));
    return Status;
  }

  DirEntryInfoSize = sizeof (EFI_FILE_INFO) + MAX_PATH_LENGTH;
  DirEntryInfo     = AllocatePool (DirEntryInfoSize);
  if (DirEntryInfo == NULL) {
    Root->Close (Dir);
    return EFI_OUT_OF_RESOURCES;
  }

  DEBUG ((DEBUG_INFO, "FdtDxe: Processing overlays in '%s'\n", Path));

  while (TRUE) {
    CurrentInfoSize = DirEntryInfoSize;
    Status          = Dir->Read (Dir, &CurrentInfoSize, (VOID *)DirEntryInfo);
    if (EFI_ERROR (Status) || (CurrentInfoSize == 0)) {
      // End of the directory, or an entry with a name too long to read
      Status = EFI_SUCCESS;
      break;
    }

    if (DirEntryInfo->Attribute & EFI_FILE_DIRECTORY) {
      continue;
    }

    if (!StrEndsWith (DirEntryInfo->FileName, L".dtbo")) {
      continue;
    }

    DEBUG ((DEBUG_INFO, "FdtDxe: Installing overlay '%s'\n", DirEntryInfo->FileName));

    Status = ReadFdtFromFilePath (Dir, DirEntryInfo->FileName, &DirEntryInfo->FileSize, &FdtOverlay);
    if (EFI_ERROR (Status)) {
      if (Status == EFI_OUT_OF_RESOURCES) {
        break;
      }

      Status = EFI_SUCCESS;
      continue;
    }

    if (FdtUsedSize (*Fdt) + DirEntryInfo->FileSize >= FdtTotalSize (*Fdt)) {
      //
      // Expand the buffer by at least 8 KB, so we don't end up
      // reallocating for every small overlay.
      //
      Status = FdtOpenIntoAlloc (
                 Fdt,
                 NULL,
                 FdtTotalSize (*Fdt) + MAX (DirEntryInfo->FileSize, SIZE_8KB)
                 );
      if (EFI_ERROR (Status)) {
        FreePool (FdtOverlay);
        break;
      }
    }

    Ret = FdtOverlayApply (*Fdt, FdtOverlay);
    FreePool (FdtOverlay);
    if (Ret != 0) {
      DEBUG ((
        DEBUG_ERROR,
        "FdtDxe: Failed to apply overlay '%s'. Ret=%a\n",
        DirEntryInfo->FileName,
        FdtStrerror (Ret)
        ));

      //
      // The FDT is damaged at this point, we can't continue.
      //
      Status = EFI_LOAD_ERROR;
      break;
    }

    *OverlaysCount += 1;
  }

  FreePool (DirEntryInfo);
  Root->Close (Dir);

  return Status;
}

STATIC CHAR16  *mDtbOverrideBasePaths[] = {
  NULL,
  L"\\dtb",
  L"\\dtb\\base",
  L"\\dtb\\rockchip",
};

STATIC CHAR16  *mDtbOverrideOverlayPaths[] = {
  NULL,
  L"\\dtb\\overlays",
  L"\\dtb\\overlays\\!",
};

/**
  A path setting (ConfigDxe), or NULL when it is unset or only blanks.
**/
STATIC
CHAR16 *
GetPathVariable (
  IN CHAR16  *Name
  )
{
  EFI_STATUS                       Status;
  UINTN                            Size;
  FDT_OVERRIDE_PATH_VARSTORE_DATA  *Var;
  UINTN                            Index;

  Var = AllocateZeroPool (sizeof (*Var) + sizeof (CHAR16));
  if (Var == NULL) {
    return NULL;
  }

  Size   = sizeof (*Var);
  Status = gRT->GetVariable (Name, &gConfigDxeFormSetGuid, NULL, &Size, Var);
  if (EFI_ERROR (Status)) {
    FreePool (Var);
    return NULL;
  }

  for (Index = 0; Index < FDT_OVERRIDE_PATH_MAX_SIZE && Var->Path[Index] != L'\0'; Index++) {
    if (Var->Path[Index] != L' ') {
      return Var->Path;     // Path is the first member: freeing it frees Var
    }
  }

  FreePool (Var);
  return NULL;
}

STATIC
EFI_STATUS
FdtBuildOverridePaths (
  VOID
  )
{
  UINTN        Index;
  CONST CHAR8  *FdtName;
  UINTN        FdtNameLen;
  CHAR16       *OriginalPath;
  CHAR16       *Path;
  UINTN        PathSize;
  UINTN        BasePathLen;

  FdtName    = (CONST CHAR8 *)FixedPcdGetPtr (PcdDeviceTreeName);
  FdtNameLen = AsciiStrLen (FdtName);

  //
  // Base FDT override files. A directory gets the board's FDT file name
  // appended; a board without one only takes a file path.
  //
  mDtbOverrideBasePaths[0] = GetPathVariable (L"FdtOverrideBasePath");

  for (Index = 0; Index < ARRAY_SIZE (mDtbOverrideBasePaths); Index++) {
    OriginalPath = mDtbOverrideBasePaths[Index];
    if (OriginalPath == NULL) {
      continue;
    }

    if (!StrEndsWith (OriginalPath, L".dtb")) {
      if (FdtNameLen == 0) {
        mDtbOverrideBasePaths[Index] = NULL;
        continue;
      }

      BasePathLen = StrLen (OriginalPath);
      PathSize    = sizeof (CHAR16) * (BasePathLen + 1 + FdtNameLen + 4 + 1);
      Path        = AllocatePool (PathSize);
      if (Path == NULL) {
        return EFI_OUT_OF_RESOURCES;
      }

      UnicodeSPrint (Path, PathSize, L"%s\\%a.dtb", OriginalPath, FdtName);
      mDtbOverrideBasePaths[Index] = Path;
    }
  }

  //
  // Overlay directories. One ending in "!" gets the board's FDT name in
  // place of the "!".
  //
  mDtbOverrideOverlayPaths[0] = GetPathVariable (L"FdtOverrideOverlayPath");

  for (Index = 0; Index < ARRAY_SIZE (mDtbOverrideOverlayPaths); Index++) {
    OriginalPath = mDtbOverrideOverlayPaths[Index];
    if (OriginalPath == NULL) {
      continue;
    }

    if (StrEndsWith (OriginalPath, L"!")) {
      if (FdtNameLen == 0) {
        mDtbOverrideOverlayPaths[Index] = NULL;
        continue;
      }

      BasePathLen = StrLen (OriginalPath) - 1;
      PathSize    = sizeof (CHAR16) * (BasePathLen + FdtNameLen + 1);
      Path        = AllocatePool (PathSize);
      if (Path == NULL) {
        return EFI_OUT_OF_RESOURCES;
      }

      UnicodeSPrint (Path, PathSize, L"%.*s%a", BasePathLen, OriginalPath, FdtName);
      mDtbOverrideOverlayPaths[Index] = Path;
    }
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
FdtProcessFileSystem (
  IN  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *FileSystem
  )
{
  EFI_STATUS         Status;
  EFI_FILE_PROTOCOL  *Root;
  UINTN              Index;
  CHAR16             *Path;
  VOID               *Fdt          = NULL;
  VOID               *NewFdt       = NULL;
  VOID               *FdtToInstall = NULL;
  UINTN              OverlaysCount = 0;
  INT32              Ret;

  Status = FileSystem->OpenVolume (FileSystem, &Root);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  //
  // A base FDT override.
  //
  Status = EFI_NOT_FOUND;
  for (Index = 0; Index < ARRAY_SIZE (mDtbOverrideBasePaths); Index++) {
    Path = mDtbOverrideBasePaths[Index];
    if (Path == NULL) {
      continue;
    }

    Status = ReadFdtFromFilePath (Root, Path, NULL, &Fdt);
    if (!EFI_ERROR (Status)) {
      DEBUG ((DEBUG_INFO, "FdtDxe: Loaded FDT override '%s'\n", Path));
      break;
    }
  }

  if (Fdt == NULL) {
    if (mPlatformFdt == NULL) {
      Root->Close (Root);
      return EFI_NOT_FOUND;
    }

    Fdt = mPlatformFdt;
  }

  //
  // Work on a copy, so the original survives a failed overlay.
  //
  Status = FdtOpenIntoAlloc (&Fdt, &NewFdt, FdtTotalSize (Fdt));
  if (EFI_ERROR (Status)) {
    if (Fdt != mPlatformFdt) {
      FreePool (Fdt);
    }

    Root->Close (Root);
    return Status;
  }

  if ((PcdGet8 (PcdFdtOverrideFixup) != 0) && (Fdt != mPlatformFdt)) {
    ApplyPlatformFdtFixups (&NewFdt);
  }

  for (Index = 0; Index < ARRAY_SIZE (mDtbOverrideOverlayPaths); Index++) {
    Path = mDtbOverrideOverlayPaths[Index];
    if (Path == NULL) {
      continue;
    }

    Status = InstallOverlaysFromDirectoryPath (Root, Path, &NewFdt, &OverlaysCount);
    if ((Status == EFI_LOAD_ERROR) || (Status == EFI_OUT_OF_RESOURCES)) {
      break;
    }

    Status = EFI_SUCCESS;
  }

  Root->Close (Root);

  if (!EFI_ERROR (Status)) {
    Ret = FdtCheckHeader (NewFdt);
    if (Ret == 0) {
      if ((Fdt != mPlatformFdt) || (OverlaysCount > 0)) {
        FdtToInstall = NewFdt;
        DEBUG ((DEBUG_INFO, "FdtDxe: Using FDT with %u overlays merged\n", OverlaysCount));
      }
    } else {
      DEBUG ((DEBUG_ERROR, "FdtDxe: New FDT has an invalid header. Ret=%a\n", FdtStrerror (Ret)));
    }
  }

  if (FdtToInstall != NewFdt) {
    FreePool (NewFdt);
  }

  //
  // The overlays failed: fall back to the base override alone, if any.
  //
  if (Fdt != mPlatformFdt) {
    if (FdtToInstall == NULL) {
      FdtToInstall = Fdt;
      DEBUG ((DEBUG_INFO, "FdtDxe: Using the FDT override without overlays\n"));
    } else {
      FreePool (Fdt);
    }
  }

  if (FdtToInstall != NULL) {
    Status = gBS->InstallConfigurationTable (&gFdtTableGuid, FdtToInstall);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "FdtDxe: Failed to install the new FDT. Status=%r\n", Status));
      if (FdtToInstall != mPlatformFdt) {
        FreePool (FdtToInstall);
      }
    }
  } else if (!EFI_ERROR (Status)) {
    Status = EFI_NOT_FOUND;
  }

  return Status;
}

STATIC
UINTN
GetParentDevicePathSize (
  IN CONST EFI_DEVICE_PATH_PROTOCOL  *DevicePath
  )
{
  CONST EFI_DEVICE_PATH_PROTOCOL  *Node;

  if ((DevicePath == NULL) || IsDevicePathEnd (DevicePath)) {
    return 0;
  }

  Node = DevicePath;

  while (!IsDevicePathEnd (NextDevicePathNode (Node))) {
    Node = NextDevicePathNode (Node);
  }

  return (UINTN)((UINT8 *)Node - (UINT8 *)DevicePath);
}

/**
  Look for an override on every file system of the disk an image was
  loaded from.
**/
STATIC
EFI_STATUS
FdtProcessLoadedImage (
  IN EFI_LOADED_IMAGE_PROTOCOL  *LoadedImage
  )
{
  EFI_STATUS                       Status;
  EFI_DEVICE_PATH_PROTOCOL         *ImageDevicePath;
  UINTN                            DevicePathSize;
  EFI_DEVICE_PATH_PROTOCOL         *DevicePath;
  EFI_HANDLE                       *Handles;
  UINTN                            HandleCount;
  UINTN                            Index;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *FileSystem;

  if ((LoadedImage == NULL) || (LoadedImage->DeviceHandle == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  ImageDevicePath = DevicePathFromHandle (LoadedImage->DeviceHandle);
  if (ImageDevicePath == NULL) {
    return EFI_NOT_FOUND;
  }

  DevicePathSize = GetParentDevicePathSize (ImageDevicePath);
  if (DevicePathSize == 0) {
    DevicePathSize = GetDevicePathSize (ImageDevicePath);
  }

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &HandleCount, &Handles);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = EFI_NOT_FOUND;

  for (Index = 0; Index < HandleCount; Index++) {
    DevicePath = DevicePathFromHandle (Handles[Index]);
    if ((DevicePath == NULL) || (GetDevicePathSize (DevicePath) < DevicePathSize)) {
      continue;
    }

    if (CompareMem (DevicePath, ImageDevicePath, DevicePathSize) != 0) {
      continue;
    }

    Status = gBS->HandleProtocol (Handles[Index], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&FileSystem);
    if (EFI_ERROR (Status)) {
      continue;
    }

    Status = FdtProcessFileSystem (FileSystem);
    if (EFI_ERROR (Status)) {
      if (Status != EFI_NOT_FOUND) {
        DEBUG ((DEBUG_ERROR, "FdtDxe: Failed to process a file system. Status=%r\n", Status));
      }

      continue;
    }

    break;
  }

  FreePool (Handles);

  return Status;
}

STATIC
VOID
EFIAPI
NotifyLoadedImage (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_STATUS                 Status;
  EFI_HANDLE                 *Handles;
  UINTN                      HandleCount;
  EFI_LOADED_IMAGE_PROTOCOL  *LoadedImage;

  while (TRUE) {
    Status = gBS->LocateHandleBuffer (
                    ByRegisterNotify,
                    NULL,
                    mLoadedImageEventRegistration,
                    &HandleCount,
                    &Handles
                    );
    if (EFI_ERROR (Status)) {
      break;
    }

    Status = gBS->HandleProtocol (Handles[0], &gEfiLoadedImageProtocolGuid, (VOID **)&LoadedImage);
    FreePool (Handles);
    if (EFI_ERROR (Status)) {
      break;
    }

    FdtProcessLoadedImage (LoadedImage);
  }
}

STATIC
VOID
EFIAPI
NotifyReadyToBoot (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_STATUS  Status;
  VOID        *Dtb;

  gBS->CloseEvent (Event);

  //
  // The screen has a mode by now, which it did not have when the tree
  // was installed. Only the firmware's own tree: an override installed
  // later gets its fix-ups when it is loaded.
  //
  if (!EFI_ERROR (EfiGetSystemConfigurationTable (&gFdtTableGuid, &Dtb)) && (Dtb == mPlatformFdt)) {
    FdtFixupForceGop (Dtb);
    FdtFixupDsiTouch (Dtb);
  }

  if (PcdGet8 (PcdFdtSupportOverrides) == 0) {
    return;
  }

  Status = FdtBuildOverridePaths ();
  if (EFI_ERROR (Status)) {
    return;
  }

  EfiCreateProtocolNotifyEvent (
    &gEfiLoadedImageProtocolGuid,
    TPL_CALLBACK,
    NotifyLoadedImage,
    NULL,
    &mLoadedImageEventRegistration
    );
}

/*
 * ---------------------------------------------------------------------
 * EFI_DT_FIXUP_PROTOCOL
 * ---------------------------------------------------------------------
 *
 * A loader that brings its own device tree (systemd-stub, Ubuntu's
 * stubble with its DTBs bundled, U-Boot style loaders) installs that tree
 * in place of the firmware's, and then the OS would get none of the
 * fix-ups above: no simple-framebuffer, the VOP and DSI enabled again
 * with their clocks and power domain left to be turned off, no touch
 * controller.  Such loaders call this protocol, when the firmware has it,
 * on their tree before they install it; it applies the same fix-ups.
 *
 * The interface is U-Boot's (include/efi_dt_fixup.h); U-Boot's
 * efi_dt_fixup() is the model for the sizes and the flags.
 */

/**
  Keep the boot services from handing out a range the tree reserves.
  No-map ranges become EfiReservedMemoryType, the others boot services
  data, the OS reserving them itself from the tree.  A range already
  allocated or not in the memory map is left alone: best effort.
**/
STATIC
VOID
DtFixupReserveRange (
  IN UINT64   Base,
  IN UINT64   Size,
  IN BOOLEAN  NoMap
  )
{
  EFI_STATUS            Status;
  EFI_PHYSICAL_ADDRESS  Address;
  UINT64                End;

  if (Size == 0) {
    return;
  }

  Address = Base & ~(UINT64)EFI_PAGE_MASK;
  End     = ALIGN_VALUE (Base + Size, EFI_PAGE_SIZE);
  Status  = gBS->AllocatePages (
                   AllocateAddress,
                   NoMap ? EfiReservedMemoryType : EfiBootServicesData,
                   EFI_SIZE_TO_PAGES (End - Address),
                   &Address
                   );
  DEBUG ((
    DEBUG_INFO,
    "FdtDxe: DT fixup: reserve 0x%lx-0x%lx%a: %r\n",
    Base,
    Base + Size - 1,
    NoMap ? " no-map" : "",
    Status
    ));
}

STATIC
UINT64
DtFixupReadCells (
  IN CONST UINT32  *Cells,
  IN UINT32        Count
  )
{
  UINT64  Value;

  Value = 0;
  while (Count-- > 0) {
    Value = LShiftU64 (Value, 32) | Fdt32ToCpu (*Cells++);
  }

  return Value;
}

/**
  The reserve map, and the children of /reserved-memory that have a reg.
**/
STATIC
VOID
DtFixupReserveMemory (
  IN CONST VOID  *Fdt
  )
{
  INTN          Index;
  INTN          Count;
  UINT64        Base;
  UINT64        Size;
  INT32         Parent;
  INT32         Node;
  INT32         Length;
  UINT32        AddressCells;
  UINT32        SizeCells;
  UINT32        EntryCells;
  CONST UINT32  *Reg;
  INT32         Cell;
  BOOLEAN       NoMap;

  Count = FdtGetNumberOfReserveMapEntries (Fdt);
  for (Index = 0; Index < Count; Index++) {
    if (FdtGetReserveMapEntry (Fdt, Index, &Base, &Size) == 0) {
      DtFixupReserveRange (Base, Size, TRUE);
    }
  }

  Parent = FdtSubnodeOffset (Fdt, 0, "reserved-memory");
  if (Parent < 0) {
    return;
  }

  AddressCells = FdtGetU32Prop (Fdt, Parent, "#address-cells", 2);
  SizeCells    = FdtGetU32Prop (Fdt, Parent, "#size-cells", 1);
  EntryCells   = AddressCells + SizeCells;
  if ((AddressCells == 0) || (AddressCells > 2) || (SizeCells > 2)) {
    return;
  }

  FdtForEachSubnode (Node, Fdt, Parent) {
    Reg = FdtGetProp (Fdt, Node, "reg", &Length);
    if ((Reg == NULL) || (Length <= 0) || !FdtNodeIsEnabled (Fdt, Node)) {
      continue;   // a dynamic region: "size" only, placed by the OS
    }

    NoMap = (FdtGetProp (Fdt, Node, "no-map", NULL) != NULL);
    for (Cell = 0; Cell + (INT32)EntryCells <= Length / (INT32)sizeof (UINT32); Cell += EntryCells) {
      Base = DtFixupReadCells (&Reg[Cell], AddressCells);
      Size = DtFixupReadCells (&Reg[Cell + AddressCells], SizeCells);
      DtFixupReserveRange (Base, Size, NoMap);
    }
  }
}

STATIC
EFI_STATUS
EFIAPI
DtFixupFixup (
  IN     EFI_DT_FIXUP_PROTOCOL  *This,
  IN OUT VOID                   *Fdt,
  IN OUT UINTN                  *BufferSize,
  IN     UINT32                 Flags
  )
{
  EFI_STATUS  Status;
  UINTN       Required;
  INT32       Ret;

  if ((This == NULL) || (Fdt == NULL) || (BufferSize == NULL) ||
      (Flags == 0) || ((Flags & ~(UINT32)EFI_DT_ALL) != 0))
  {
    return EFI_INVALID_PARAMETER;
  }

  if (FdtCheckHeader (Fdt) != 0) {
    return EFI_INVALID_PARAMETER;
  }

  DEBUG ((
    DEBUG_INFO,
    "FdtDxe: DT fixup: flags 0x%x, tree of %u bytes in a buffer of %u\n",
    Flags,
    FdtTotalSize (Fdt),
    *BufferSize
    ));

  if ((Flags & EFI_DT_APPLY_FIXUPS) != 0) {
    //
    // The fix-ups add a few KiB at most (FdtFixupForceGop and
    // FdtFixupDsiTouch); ask for the same room the firmware's own tree
    // gets.  The tree then fills the buffer, as U-Boot leaves it.
    //
    Required = MAX ((UINTN)FdtUsedSize (Fdt) + FDT_FIXUP_ROOM, (UINTN)FdtTotalSize (Fdt));
    if (*BufferSize < Required) {
      *BufferSize = Required;
      return EFI_BUFFER_TOO_SMALL;
    }

    Ret = FdtOpenInto (Fdt, Fdt, (INT32)MIN (*BufferSize, (UINTN)MAX_INT32));
    if (Ret != 0) {
      DEBUG ((DEBUG_ERROR, "FdtDxe: DT fixup: FdtOpenInto: %a\n", FdtStrerror (Ret)));
      return EFI_INVALID_PARAMETER;
    }

    ApplyFdtFixupsInPlace (Fdt);
  }

  if ((Flags & EFI_DT_RESERVE_MEMORY) != 0) {
    DtFixupReserveMemory (Fdt);
  }

  if ((Flags & EFI_DT_INSTALL_TABLE) != 0) {
    Status = gBS->InstallConfigurationTable (&gFdtTableGuid, Fdt);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "FdtDxe: DT fixup: install the tree: %r\n", Status));
      return Status;
    }
  }

  return EFI_SUCCESS;
}

STATIC EFI_DT_FIXUP_PROTOCOL  mDtFixup = {
  EFI_DT_FIXUP_PROTOCOL_REVISION,
  DtFixupFixup
};

/**
  @param  ImageHandle   of the loaded driver
  @param  SystemTable   Pointer to the System Table

  @retval EFI_SUCCESS           Protocol registered
  @retval EFI_OUT_OF_RESOURCES  Cannot allocate protocol data structure
  @retval EFI_DEVICE_ERROR      Hardware problems

**/
EFI_STATUS
EFIAPI
FdtDxeInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  INT32       Retval;
  EFI_STATUS  Status;
  VOID        *FdtImage;
  EFI_EVENT   Event;
  EFI_HANDLE  Handle;

  switch (PcdGet32 (PcdSystemTableMode)) {
    case SYSTEM_TABLE_MODE_BOTH:
    case SYSTEM_TABLE_MODE_DT:
      break;
    default:
      DEBUG ((DEBUG_ERROR, "Not installing FDT (user config)\n"));
      return EFI_SUCCESS;
  }

  FdtImage = (VOID *)(UINTN)PcdGet64 (PcdFdtBaseAddress);
  Retval   = FdtCheckHeader (FdtImage);
  if (Retval != 0) {
    DEBUG ((DEBUG_ERROR, "No devicetree passed from loader.\n"));
    return EFI_NOT_FOUND;
  }

  //
  // A copy with room for the fix-ups; the loader's stays where it is.
  //
  Status = FdtOpenIntoAlloc (&FdtImage, &mPlatformFdt, FdtTotalSize (FdtImage) + EFI_PAGE_SIZE * 2);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = ApplyPlatformFdtFixups (&mPlatformFdt);
  if (EFI_ERROR (Status)) {
    FreePool (mPlatformFdt);
    mPlatformFdt = NULL;
    return Status;
  }

  DEBUG ((DEBUG_INFO, "Installed devicetree at address %p\n", mPlatformFdt));
  Status = gBS->InstallConfigurationTable (&gFdtTableGuid, mPlatformFdt);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Couldn't register devicetree: %r\n", Status));
    FreePool (mPlatformFdt);
    mPlatformFdt = NULL;
    return Status;
  }

  //
  // For loaders that bring their own tree. Without it they boot all the
  // same, with their tree as it is.
  //
  Handle = NULL;
  Status = gBS->InstallMultipleProtocolInterfaces (&Handle, &gEfiDtFixupProtocolGuid, &mDtFixup, NULL);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "FdtDxe: DT fixup protocol: %r\n", Status));
  }

  if ((PcdGet8 (PcdFdtForceGop) != 0) || (PcdGet8 (PcdFdtDsiTouch) != 0) ||
      (PcdGet8 (PcdFdtSupportOverrides) != 0))
  {
    Status = gBS->CreateEventEx (
                    EVT_NOTIFY_SIGNAL,
                    TPL_CALLBACK,
                    NotifyReadyToBoot,
                    NULL,
                    &gEfiEventReadyToBootGuid,
                    &Event
                    );
    ASSERT_EFI_ERROR (Status);
  }

  return EFI_SUCCESS;
}
