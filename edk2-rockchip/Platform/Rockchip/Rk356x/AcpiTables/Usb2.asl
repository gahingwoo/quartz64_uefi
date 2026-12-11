/** @file
*  USB2 devices.
*
*  Copyright (c) 2022, Jared McNeill <jmcneill@invisible.ca>
*
*  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <IndustryStandard/Acpi60.h>

//
// A board may hide the EHCI controllers from the OS. Windows' inbox
// usbehci uses atomic instructions on its uncached transfer descriptors;
// on Rockchip SoCs that is an external abort, WHEA_UNCORRECTABLE_ERROR
// (0x124, SEA) as soon as a device enumerates on an EHCI port
// (jaredmcneill/quartz64_uefi issue #2; edk2-rk3588 hides EHCI from
// Windows for the same reason).
//
#ifndef RK356X_EHC0_STA
#define RK356X_EHC0_STA FixedPcdGet8(PcdEhc0Status)
#endif
#ifndef RK356X_EHC1_STA
#define RK356X_EHC1_STA FixedPcdGet8(PcdEhc1Status)
#endif

//
// A board may also give EHCI a vendor _HID instead of PNP0D20, the way
// edk2-rk3588 does for Windows (RKCP0D20). Windows' inbox usbehci then
// does not bind; the usbehci_nointerlocked package of
// worproject/Rockchip-Windows-Drivers (or the inbox driver of Windows 11
// 24H2 and later with NoInterlockedOpOnCommonBuffers set) does, and keeps
// its atomics off the uncached descriptors. OSes that match PNP0D20 only
// (Linux ehci-platform) no longer bind either.
//
#ifndef RK356X_EHCI_HID
#define RK356X_EHCI_HID "PNP0D20"
#endif

// USB OHCI Host Controller
Device (OHC0) {
    Name (_HID, "PRP0001")
    Name (_CLS, Package() { 0x0c, 0x03, 0x10 })
    Name (_UID, Zero)
    Name (_CCA, Zero)

    Name (_DSD, Package () {
        ToUUID("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
            Package () { "compatible", "generic-ohci" },
        }
    })

    Method (_CRS, 0x0, Serialized) {
        Name (RBUF, ResourceTemplate() {
            Memory32Fixed (ReadWrite, 0xFD840000, 0x40000)
            Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 163 }
        })
        Return (RBUF)
    }

    Name (_STA, FixedPcdGet8(PcdOhc0Status))

    Device (RHUB) {
        Name (_ADR, 0)
        Device (PRT1) {
            Name (_ADR, 1)
            Name (_UPC, Package() {
                0xFF,         // Port is connectable
                0x00,         // Connector type - Type 'A'
                0x00000000,   // Reserved, must be zero
                0x00000000    // Reserved, must be zero
            })
            Name (_PLD, Package (0x01) {
                ToPLD (
                PLD_Revision            = 0x2,
                PLD_IgnoreColor         = 0x1,
                PLD_UserVisible         = 0x1,
                PLD_Panel               = "UNKNOWN",
                PLD_VerticalPosition    = "UPPER",
                PLD_HorizontalPosition  = "LEFT",
                PLD_Shape               = "HORIZONTALRECTANGLE",
                PLD_Ejectable           = 0x1,
                PLD_EjectRequired       = 0x1,
                )
            })
        } // PRT1
    } // RHUB
} // OHC0

// USB EHCI Host Controller
Device (EHC0) {
    Name (_HID, RK356X_EHCI_HID)
    Name (_UID, Zero)
    Name (_CCA, Zero)

    Method (_CRS, 0x0, Serialized) {
        Name (RBUF, ResourceTemplate() {
            Memory32Fixed (ReadWrite, 0xFD800000, 0x40000)
            Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 162 }
        })
        Return (RBUF)
    }

    Name (_STA, RK356X_EHC0_STA)

    Device (RHUB) {
        Name (_ADR, 0)
        Device (PRT1) {
            Name (_ADR, 1)
            Name (_UPC, Package() {
            0xFF,         // Port is connectable
            0x00,         // Connector type - Type 'A'
            0x00000000,   // Reserved, must be zero
            0x00000000    // Reserved, must be zero
            })
            Name (_PLD, Package (0x01) {
            ToPLD (
                PLD_Revision            = 0x2,
                PLD_IgnoreColor         = 0x1,
                PLD_UserVisible         = 0x1,
                PLD_Panel               = "UNKNOWN",
                PLD_VerticalPosition    = "UPPER",
                PLD_HorizontalPosition  = "LEFT",
                PLD_Shape               = "HORIZONTALRECTANGLE",
                PLD_Ejectable           = 0x1,
                PLD_EjectRequired       = 0x1,
            )
            })
        } // PRT1
    } // RHUB
} // EHC0

// USB OHCI Host Controller
Device (OHC1) {
    Name (_HID, "PRP0001")
    Name (_CLS, Package() { 0x0c, 0x03, 0x10 })
    Name (_UID, One)
    Name (_CCA, Zero)

    Name (_DSD, Package () {
        ToUUID("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
            Package () { "compatible", "generic-ohci" },
        }
    })

    Method (_CRS, 0x0, Serialized) {
        Name (RBUF, ResourceTemplate() {
            Memory32Fixed (ReadWrite, 0xFD8C0000, 0x40000)
            Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 166 }
        })
        Return (RBUF)
    }

    Name (_STA, FixedPcdGet8(PcdOhc1Status))

    Device (RHUB) {
        Name (_ADR, 0)
        Device (PRT1) {
            Name (_ADR, 1)
            Name (_UPC, Package() {
                0xFF,         // Port is connectable
                0x00,         // Connector type - Type 'A'
                0x00000000,   // Reserved, must be zero
                0x00000000    // Reserved, must be zero
            })
            Name (_PLD, Package (0x01) {
                ToPLD (
                PLD_Revision            = 0x2,
                PLD_IgnoreColor         = 0x1,
                PLD_UserVisible         = 0x1,
                PLD_Panel               = "UNKNOWN",
                PLD_VerticalPosition    = "LOWER",
                PLD_HorizontalPosition  = "LEFT",
                PLD_Shape               = "HORIZONTALRECTANGLE",
                PLD_Ejectable           = 0x1,
                PLD_EjectRequired       = 0x1,
                )
            })
        } // PRT1
    } // RHUB
} // OHC1

// USB EHCI Host Controller
Device (EHC1) {
    Name (_HID, RK356X_EHCI_HID)
    Name (_UID, One)
    Name (_CCA, Zero)

    Method (_CRS, 0x0, Serialized) {
        Name (RBUF, ResourceTemplate() {
            Memory32Fixed (ReadWrite, 0xFD880000, 0x40000)
            Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 165 }
        })
        Return (RBUF)
    }

    Name (_STA, RK356X_EHC1_STA)

    Device (RHUB) {
        Name (_ADR, 0)
        Device (PRT1) {
            Name (_ADR, 1)
            Name (_UPC, Package() {
                0xFF,         // Port is connectable
                0x00,         // Connector type - Type 'A'
                0x00000000,   // Reserved, must be zero
                0x00000000    // Reserved, must be zero
            })
            Name (_PLD, Package (0x01) {
                ToPLD (
                PLD_Revision            = 0x2,
                PLD_IgnoreColor         = 0x1,
                PLD_UserVisible         = 0x1,
                PLD_Panel               = "UNKNOWN",
                PLD_VerticalPosition    = "LOWER",
                PLD_HorizontalPosition  = "LEFT",
                PLD_Shape               = "HORIZONTALRECTANGLE",
                PLD_Ejectable           = 0x1,
                PLD_EjectRequired       = 0x1,
                )
            })
        } // PRT1
    } // RHUB
} // EHC1