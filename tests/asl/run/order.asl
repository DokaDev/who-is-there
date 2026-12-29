/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Writes down in which order the methods at the start are called. */
DefinitionBlock("", "DSDT", 2, "WHO", "ORDER", 1)
{
    Name(LOGS, "")
    Method(LOGG, 1, Serialized) {Concatenate(LOGS, Arg0, LOGS)}
    /* In parts: acpiexec prints only the beginning of a long string that is the value of a name. */
    Method(LOG0) {Return(Mid(LOGS, 0, 60))}
    Method(LOG1) {Return(Mid(LOGS, 60, 60))}
    Method(LOG2) {Return(Mid(LOGS, 120, 60))}
    Method(LOG3) {Return(Mid(LOGS, 180, 60))}
    Method(REGS, 3, Serialized) {
        LOGG(Arg0) LOGG(".REG") LOGG(ToDecimalString(Arg1)) LOGG("=") LOGG(ToDecimalString(Arg2)) LOGG(" ")
    }
    LOGG("table ")
    Method(_INI) {LOGG("root.INI ")}
    /* acpiexec also calls it for the space of pins (8), for which there is no region here. */
    Method(_REG, 2) {If (Arg0 != 8) {REGS("root", Arg0, Arg1)}}
    Scope(\_SB) {
        Method(_INI) {LOGG("SB.INI ")}
        Method(_STA) {LOGG("SB.STA ") Return(15)}
        Device(PCI0) {
            Name(_HID, EisaId("PNP0A03"))
            Method(_STA) {LOGG("PCI0.STA ") Return(15)}
            Method(_INI) {LOGG("PCI0.INI ")}
            Method(_REG, 2) {REGS("PCI0", Arg0, Arg1)}
            OperationRegion(PCIA, PCI_Config, 0, 16)
            OperationRegion(PCIB, PCI_Config, 16, 16)
            Device(EC00) {
                Name(_HID, EisaId("PNP0C09"))
                OperationRegion(ECRG, EmbeddedControl, 0, 255)
                Method(_REG, 2) {REGS("EC", Arg0, Arg1)}
                Method(_INI) {LOGG("EC.INI ")}
            }
            Device(CMOS) {
                Name(_ADR, 1)
                OperationRegion(CMRG, SystemCMOS, 0, 64)
                OperationRegion(IORG, SystemIO, 0x70, 2)
                Method(_REG, 2) {REGS("CMOS", Arg0, Arg1)}
            }
        }
        Device(GONE) {
            Name(_ADR, 2)
            Method(_STA) {LOGG("GONE.STA ") Return(0)}
            Method(_INI) {LOGG("GONE.INI ")}
            Device(LOWR) {Name(_ADR, 0) Method(_INI) {LOGG("GONE.LOWR.INI ")}}
        }
        Device(FUNC) {
            Name(_ADR, 3)
            Method(_STA) {LOGG("FUNC.STA ") Return(8)}
            Method(_INI) {LOGG("FUNC.INI ")}
            Device(LOWR) {Name(_ADR, 0) Method(_INI) {LOGG("FUNC.LOWR.INI ")}}
        }
        Device(NOIN) {
            Name(_ADR, 4)
            Method(_STA) {LOGG("NOIN.STA ") Return(15)}
        }
        Device(FAIL) {
            Name(_ADR, 5)
            Method(_STA) {LOGG("FAIL.STA ") Store(0, Local0) Divide(1, Local0, , Local1) Return(Local1)}
            Method(_INI) {LOGG("FAIL.INI ")}
            Device(LOWR) {Name(_ADR, 0) Method(_INI) {LOGG("FAIL.LOWR.INI ")}}
        }
        ThermalZone(THRM) {Method(_INI) {LOGG("THRM.INI ")}}
        PowerResource(POWR, 0, 0) {Method(_INI) {LOGG("POWR.INI ")}}
    }
}
