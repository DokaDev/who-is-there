/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Registers and buffers, bit by bit. They begin with 0. */
DefinitionBlock ("", "DSDT", 2, "WHO", "FIELDS", 1)
{
    OperationRegion (MEMR, SystemMemory, 0xE0000000, 0x100)
    Field (MEMR, DWordAcc, NoLock, Preserve) { AAAA, 4, BBBB, 12, CCCC, 24, DDDD, 32, Offset (0x10), LONG, 128, ODDL, 67 }
    Field (MEMR, ByteAcc, NoLock, Preserve) { BYT0, 8, BYT1, 8, BYT2, 8, BYT3, 8, BYT4, 8, Offset (0x40), ACR0, 13, ACR1, 21 }
    Field (MEMR, WordAcc, NoLock, WriteAsOnes) { Offset (0x50), ONE0, 3, , 2, ONE1, 5 }
    Field (MEMR, WordAcc, NoLock, WriteAsZeros) { Offset (0x52), ZER0, 3, , 2, ZER1, 5 }
    Field (MEMR, DWordAcc, NoLock, Preserve) { Offset (0x50), SEEN, 32 }
    Field (MEMR, QWordAcc, NoLock, Preserve) { Offset (0x58), QUAD, 64, HALF, 33, REST, 31 }
    Field (MEMR, AnyAcc, NoLock, Preserve) { Offset (0x70), ANY0, 32, ANY1, 7, ANY2, 9 }

    OperationRegion (PORT, SystemIO, 0x70, 4)
    Field (PORT, ByteAcc, NoLock, Preserve) { INDX, 8, DATA, 8, BANK, 8 }
    IndexField (INDX, DATA, ByteAcc, NoLock, Preserve) { Offset (0x10), IDX0, 8, IDX1, 16, IDX2, 3, IDX3, 13 }
    BankField (MEMR, BANK, 0, ByteAcc, NoLock, Preserve) { Offset (0x80), BNK0, 8 }
    BankField (MEMR, BANK, 3, ByteAcc, NoLock, Preserve) { Offset (0x81), BNK3, 12 }

    /* The index counts bytes, also if the data has 16 bits. */
    OperationRegion (POR2, SystemIO, 0x90, 4)
    Field (POR2, WordAcc, NoLock, Preserve) { INDW, 16, DATW, 16 }
    IndexField (INDW, DATW, WordAcc, NoLock, Preserve) { Offset (6), IDXW, 16 }
    /* Partly behind the end of its region. */
    Name (SIZE, 2)
    OperationRegion (SMAL, SystemMemory, 0xE0001000, SIZE)
    Field (SMAL, ByteAcc, NoLock, Preserve) { INSD, 16, OUTS, 8 }

    Device (\_SB.PCI0)
    {
        Name (_HID, EisaId ("PNP0A03"))
        Device (DEV0)
        {
            Name (_ADR, 0x00030002)
            OperationRegion (CONF, PCI_Config, 0x40, 0x10)
            Field (CONF, DWordAcc, NoLock, Preserve) { CNF0, 16, CNF1, 16 }
            Method (CONW) { CNF1 = 0xBEEF CNF0 = 0x1234 Return ((CNF1 << 16) | CNF0) }
        }
    }

    Method (F000) { AAAA = 0x5 BBBB = 0xABC CCCC = 0x123456 DDDD = 0xFFFFFFFF Return (AAAA) }
    Method (F001) { Return (Package () { 1, 2 }) }
    Method (F002) { Return (BYT0) }
    Method (F003) { Return (BYT1) }
    Method (F004) { Return (BYT2 | (BYT3 << 8) | (BYT4 << 16)) }
    Method (F005) { Return (CCCC) }
    Method (F006) { AAAA = 0x1F Return (BYT0) }
    Method (L000) { LONG = Buffer () { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 } Return (LONG) }
    Method (L001) { LONG = "abcdefghij" Return (LONG) }
    Method (L002) { LONG = 0x1122334455667788 Return (LONG) }
    Method (L003) { ODDL = Buffer () { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF } Return (ODDL) }
    Method (L004) { Return (LONG) }
    Method (L005) { LONG = Buffer () { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18 } Return (LONG) }
    Method (X000) { ACR0 = 0x1FFF ACR1 = 0x155555 Return (ACR0) }
    Method (X001) { Return (ACR1) }
    Method (O000) { SEEN = 0x0F0F0F0F ONE0 = 2 Return (SEEN) }
    Method (O001) { SEEN = 0x0F0F0F0F ZER1 = 2 Return (SEEN) }
    Method (Q000) { QUAD = 0x1122334455667788 HALF = 0x1FFFFFFFF REST = 0x12345678 Return (QUAD) }
    Method (Q001) { Return (HALF) }
    Method (Q002) { Return (REST) }
    Method (Y000) { ANY0 = 0x89ABCDEF ANY1 = 0x55 ANY2 = 0x1AA Return (ANY0 + ANY1 + ANY2) }
    Method (I000) { IDX0 = 0x11 Return (IDX0) }
    Method (I001) { IDX1 = 0x2233 Return (IDX1) }
    Method (I002) { Return (INDX) }
    Method (I003) { IDX2 = 5 IDX3 = 0x1234 Return (IDX2) }
    Method (I004) { Return (IDX3) }
    Method (I005) { IDXW = 0x55AA Return (INDW) }
    Method (E000) { INSD = 0x1234 Return (INSD) }
    Method (E001) { OUTS = 1 Return (OUTS) }
    Method (B000) { BNK0 = 0x44 Return (BANK) }
    Method (B001) { BNK3 = 0xCDE Return (BNK3) }
    Method (B002) { Return (BANK) }
    Method (B003) { Return (BNK0) }

    /* Fields of a buffer. */
    Name (BUFF, Buffer (16) { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 })
    CreateBitField (BUFF, 9, BIT9)
    CreateByteField (BUFF, 3, BYTE)
    CreateWordField (BUFF, 4, WORD)
    CreateDWordField (BUFF, 5, DWRD)
    CreateQWordField (BUFF, 8, QWRD)
    CreateField (BUFF, 13, 11, SOME)
    CreateField (BUFF, 3, 90, MANY)
    Method (C000) { Return (BIT9) }
    Method (C001) { Return (BYTE) }
    Method (C002) { Return (WORD) }
    Method (C003) { Return (DWRD) }
    Method (C004) { Return (QWRD) }
    Method (C005) { Return (SOME) }
    Method (C006) { Return (MANY) }
    Method (C007) { BIT9 = 1 BYTE = 0x1FF WORD = 0xAAAA SOME = 0x7FF Return (BUFF) }
    Method (C008) { MANY = Buffer () { 0xFF, 0xFF } Return (BUFF) }
    Method (C009) { QWRD = "ABC" Return (BUFF) }
    Method (C010, 0, Serialized)
    {
        Local0 = Buffer (4) { 1, 2, 3, 4 }
        CreateWordField (Local0, 1, INNR)
        INNR = 0x5566
        Return (Local0)
    }
    Method (C011, 0, Serialized) { Local0 = Buffer (4) {} CreateDWordField (Local0, 1, OVER) Return (OVER) }
    /* A copy of a buffer is another buffer, a field belongs to the one it was made for. */
    Method (C012, 0, Serialized)
    {
        Local0 = Buffer (2) { 1, 2 }
        CreateByteField (Local0, 0, FRST)
        Local1 = Local0
        FRST = 9
        Return (DerefOf (Local0 [0]) | (DerefOf (Local1 [0]) << 8))
    }
    Method (R000) { BUFF = Buffer () { 7, 7 } Return (BUFF) }
    Method (R001) { Return (WORD) }
}
