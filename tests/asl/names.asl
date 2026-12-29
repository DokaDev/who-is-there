/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Every kind of declaration outside of methods, and every kind of path. */
DefinitionBlock("", "DSDT", 2, "WHO", "NAMES", 1)
{
    External(\_SB.GONE, DeviceObj)
    Name(\NUM0, 0)
    Name(NUM1, One)
    Name(NUM2, Ones)
    Name(NUM3, 0x12)
    Name(NUM4, 0x1234)
    Name(NUM5, 0x12345678)
    Name(NUM6, 0x123456789abcdef0)
    Name(STR0, "text")
    Name(STR1, "")
    Name(BUF0, Buffer(4) {1, 2})
    Name(BUF1, Buffer() {1, 2, 3})
    Name(BUF2, Buffer(300) {})
    Name(PKG0, Package() {1, "two", Package() {3}, NUM3, \_SB.DEV0, Buffer() {4}})
    Name(PKG1, Package(7) {1})
    Name(\_S5, Package() {5, NUM3, 0, 0})
    Mutex(MUT0, 3)
    Event(EVE0)
    OperationRegion(REG0, SystemIO, 0x70, 0x10)
    OperationRegion(REG1, SystemMemory, Add(0x1000, NUM4), NUM3)
    Field(REG0, ByteAcc, NoLock, Preserve) {
        IND0, 8, DAT0, 8,
        Offset(4), FLD0, 1, , 3, FLD1, 12,
        AccessAs(WordAcc, 0), FLD2, 16
    }
    Field(REG1, DWordAcc, Lock, WriteAsZeros) {BNK0, 4, Offset(4), FLD3, 32, FLD4, 77}
    IndexField(IND0, DAT0, ByteAcc, NoLock, WriteAsOnes) {Offset(0x10), IDX0, 8, IDX1, 300}
    BankField(REG1, BNK0, Add(1, 1), DWordAcc, NoLock, Preserve) {Offset(8), BFL0, 32}
    CreateBitField(BUF0, 3, BIT0)
    CreateByteField(BUF0, 1, BYT0)
    CreateWordField(BUF0, 1, WRD0)
    CreateDWordField(BUF0, 0, DWD0)
    CreateQWordField(BUF2, 9, QWD0)
    CreateField(BUF2, 11, 23, CRF0)
    CreateField(BUF2, 11, NUM3, CRF1)
    Method(MET0) {Name(INSI, 1) Return(INSI)}
    Method(MET2, 2, Serialized, 4) {Return(Add(Arg0, Arg1))}

    Scope(\_SB) {
        Device(DEV0) {
            Name(_HID, EisaId("PNP0A08"))
            Name(_CID, EisaId("PNP0A03"))
            Name(_ADR, 0)
            Device(DEV1) {
                Name(_ADR, 0x001f0003)
                Name(NUM1, 77)
                Alias(\NUM4, ALI0)
                Alias(^^DEV0, ALI1)
                Alias(ALI0, ALI2)
                Name(\_SB.DEV0.OUTS, 1)
                Name(^OUT1, 2)
                Name(^^OUT2, 3)
            }
            Scope(DEV1) {Name(LATE, 4)}
        }
        ThermalZone(THZ0) {Name(_TMP, 3000)}
        PowerResource(POW0, 1, 2) {Method(_STA) {Return(1)}}
        Processor(CPU0, 1, 0x410, 6) {Name(_UID, 0)}
    }
    Scope(\) {Name(ROOT, 1)}
    Scope(\_SB.DEV0.DEV1) {Method(_CRS) {Return(\BUF0)}}

    If (LEqual(MET2(1, 2), 3)) {
        Name(YES0, 1)
        Device(YDEV) {Name(_ADR, 5) Name(_STA, 0xf)}
        If (LNot(MET0())) {Name(NOT0, 1)} Else {Name(YES1, 1)}
    } Else {
        Name(NOT1, 1)
        Device(NDEV) {Name(_ADR, 6) Name(_STA, 0)}
    }
    If (CondRefOf(\_SB.GONE)) {
        Scope(\_SB.GONE) {Name(NOT2, 1)}
    }
    If (CondRefOf(\_SB.YDEV, Local0)) {
        Scope(\_SB.DEV0) {Name(YES2, 1)}
    }
    Scope(YDEV) {Name(YES3, 1)}
    Store(1, NUM0)
    MET2(3, MET2(4, 5))
}
