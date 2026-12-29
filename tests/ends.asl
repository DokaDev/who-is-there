/* SPDX-License-Identifier: GPL-2.0-or-later */
/* For tests/run.c: calls that end for each of the reasons, and accesses to registers that are written down there. */
DefinitionBlock ("", "DSDT", 2, "WHO", "ENDS", 1)
{
    Name (KEPT, 1)
    Method (DEEP) { Return (DEEP ()) }
    Method (LOOP) { KEPT = 2 While (1) {} }
    Method (GONE) { Name (HERE, 1) Return (NOPE) }
    Method (NONE) { Return (Local0) }
    Method (DIVI) { Local0 = 0 Return (1 / Local0) }
    Method (REVI) { Return (Revision) }
    Method (FILL) { Local0 = Buffer (0x40000) {} Return (Local0) }
    Method (HUGE) { Local0 = Buffer (0xFFFFFFFF) {} Return (Local0) }
    Method (NOTH) { KEPT = 3 }
    Method (FINE) { Return (KEPT) }
    Method (ADDS, 2) { Return (Arg0 + Arg1) }
    Method (WAIS) { Stall (50) Sleep (3) Return (Timer) }
    Event (EVNT)
    Method (EVER) { Return (Wait (EVNT, 0xFFFF)) }
    /* References: to themselves, to a local of a call that is over. A package with itself inside. */
    Method (SELF) { Local0 = 1 CopyObject (RefOf (Local0), Local0) Return (SizeOf (Local0)) }
    Name (LOST, 1)
    Method (SEL2) { CopyObject (RefOf (LOST), LOST) Return (SizeOf (LOST)) }
    /* Then the place of the local is not used, or used again: by the 1 of the sum, or by the same method. */
    Method (GREF, 1) { Local7 = Arg0 Return (RefOf (Local7)) }
    Method (GON1) { Return (DerefOf (GREF (5))) }
    Method (GRE0) { Local0 = 5 Return (RefOf (Local0)) }
    Method (GON2) { Return (1 + DerefOf (GRE0 ())) }
    Method (GRE2, 2) { Local0 = 6 If (Arg0) { Return (DerefOf (Arg1)) } Return (RefOf (Local0)) }
    Method (GON3) { Local1 = GRE2 (0, 0) Return (GRE2 (1, Local1)) }
    Method (GON4) { Local1 = GRE0 () Return (ObjectType (Local1)) }
    /* A name of a call that is over. Its place is used by another name, or by the same one again. */
    Method (GNAM, 0, Serialized) { Name (ABCD, 5) Return (RefOf (ABCD)) }
    Method (GON5) { Return (DerefOf (GNAM ())) }
    Method (GON6, 0, Serialized) { Local0 = GNAM () Name (WXYZ, 7) Return (DerefOf (Local0)) }
    Method (GNA2, 2, Serialized) { Name (ABCD, 5) If (Arg0) { Return (DerefOf (Arg1)) } Return (RefOf (ABCD)) }
    Method (GON7) { Local0 = GNA2 (0, 0) Return (GNA2 (1, Local0)) }
    Method (PUT9, 1) { Arg0 = 9 }
    Method (GON8, 0, Serialized) { Local0 = GNAM () Name (WXYZ, 7) PUT9 (Local0) Return (WXYZ) }
    Method (GON9, 0, Serialized) { Local0 = GNAM () Name (WXYZ, 7) Return (SizeOf (Local0)) }
    /* Kept in a name from one call of the user of the library to the next. */
    Name (KEEP, 1)
    Method (KEE1, 0, Serialized) { Name (ABCD, 5) CopyObject (RefOf (ABCD), KEEP) Return (DerefOf (KEEP)) }
    Method (KEE2, 0, Serialized) { Name (WXYZ, 7) Return (DerefOf (KEEP)) }
    Method (KEE3, 0, Serialized) { Name (WXYZ, 7) Local0 = RefOf (KEEP) DerefOf (Local0) = 9 Return (WXYZ) }
    Name (RING, Package () { 5, RING })
    Method (RNGS) { Return (SizeOf (RING)) }
    /* What is stored in a package is copied first, and that can move the package. */
    Method (MOVE)
    {
        Local1 = 0
        Local2 = Buffer (100) {}
        While (Local1 < 200)
        {
            Local0 = Package (3) {}
            Local2 [0] = Local1
            Local0 [1] = Local2
            If (DerefOf (DerefOf (Local0 [1]) [0]) != (Local1 & 0xFF)) { Return (0) }
            Local1++
        }
        Return (1)
    }
    Method (LATE) { Return (Wait (EVNT, 20)) }
    Name (PACK, Package () { 7, "text", Buffer () { 1, 2 }, Package () { 8 }, PCI0, , })

    OperationRegion (MEMR, SystemMemory, 0x1000, 0x20)
    Field (MEMR, DWordAcc, NoLock, Preserve) { LOWR, 4, UPPR, 28, WHOL, 32 }
    Field (MEMR, WordAcc, NoLock, WriteAsOnes) { Offset (8), ONEF, 4 }
    OperationRegion (NOTR, SystemMemory, 0xBAD0, 4)
    Field (NOTR, ByteAcc, NoLock, Preserve) { BADF, 8 }
    OperationRegion (PORT, SystemIO, 0x70, 2)
    Field (PORT, ByteAcc, NoLock, Preserve) { INDX, 8, DATA, 8 }
    IndexField (INDX, DATA, ByteAcc, NoLock, Preserve) { Offset (5), IDXF, 16 }
    OperationRegion (SMBR, SMBus, 0, 0x100)
    Field (SMBR, BufferAcc, NoLock, Preserve) { AccessAs (BufferAcc, AttribByte), SMBF, 8 }
    Method (WLOW) { LOWR = 5 }
    Method (WONE) { ONEF = 5 }
    OperationRegion (LARG, SystemMemory, 0x100000, 0x2000000)
    Field (LARG, ByteAcc, NoLock, Preserve) { LONG, 0x8000000 }
    Method (WLON) { LONG = 1 }
    /* From AccessAs on the accesses have another width. */
    Field (MEMR, ByteAcc, NoLock, Preserve) { Offset (12), BYTF, 8, AccessAs (WordAcc), Offset (14), WRDF, 8 }
    Method (WIDX) { IDXF = 0x1234 }

    Method (_S5, 0, Serialized) { Name (PAIR, Package () { 0, 6 }) PAIR [0] = DATA Return (PAIR) }

    Device (PCI0)
    {
        Name (_HID, EisaId ("PNP0A08"))
        Name (_CID, EisaId ("PNP0A03"))
        Name (_SEG, 1)
        Method (_BBN) { Return (0x20) }
        Name (REGS, 0)
        Method (_REG, 2) { REGS = (Arg0 << 8) | Arg1 }
        OperationRegion (ROOT, PCI_Config, 0x40, 4)
        Field (ROOT, ByteAcc, NoLock, Preserve) { ROOF, 8 }
        Device (BRID)
        {
            Name (_ADR, 0x00010000)
            Device (DEV0)
            {
                Name (_ADR, 0x00020003)
                OperationRegion (CONF, PCI_Config, 0x44, 4)
                Field (CONF, ByteAcc, NoLock, Preserve) { CONB, 8 }
                Name (REGS, 0)
                Method (_REG, 2) { REGS = (Arg0 << 8) | Arg1 }
            }
        }
        Device (EC00)
        {
            Name (_HID, EisaId ("PNP0C09"))
            Name (REGS, 0)
            Method (_REG, 2) { REGS = (Arg0 << 8) | Arg1 }
            OperationRegion (ECRG, EmbeddedControl, 0, 0x10)
            Field (ECRG, ByteAcc, NoLock, Preserve) { ECF0, 8 }
        }
        Device (EC01) /* without a region */
        {
            Name (_HID, EisaId ("PNP0C09"))
            Name (REGS, 0)
            Method (_REG, 2) { REGS = (Arg0 << 8) | Arg1 }
        }
    }
}
