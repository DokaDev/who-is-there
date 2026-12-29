/* SPDX-License-Identifier: GPL-2.0-or-later */
/* A table of version 1: numbers have 32 bits. */
DefinitionBlock ("", "DSDT", 1, "WHO", "NARROW", 1)
{
    Name (NUMB, 0xFFFFFFFF)
    OperationRegion (MEMR, SystemMemory, 0xE0000000, 0x100)
    Field (MEMR, DWordAcc, NoLock, Preserve) { HALF, 32, WIDE, 64, MORE, 33 }
    Method (N000) { NUMB++ Return (NUMB) }
    Method (N001) { Local0 = 0 Local0-- Return (Local0) }
    Method (N002) { Local0 = 0x12345678 Return (Local0 << 8) }
    Method (N003) { Local0 = 0x12345678 Return (Local0 * Local0) }
    Method (N004) { Local0 = 1 Return (Local0 << 32) }
    Method (N005) { Return (!Zero) }
    Method (N006) { Return (~0) }
    Method (N007) { HALF = 0x89ABCDEF Return (HALF) }
    Method (N008) { WIDE = Buffer () { 1, 2, 3, 4, 5, 6, 7, 8 } Return (WIDE) }
    Method (N009) { MORE = Buffer () { 1, 2, 3, 4, 1 } Return (MORE) }
    Method (N010) { Return (ToInteger ("0x123456789")) }
    Method (N011) { Local0 = Buffer () { 1, 2, 3, 4, 5, 6, 7, 8 } Return (ToInteger (Local0)) }
    Method (N012) { Local0 = 0x1234 Return (ToBuffer (Local0)) }
    Method (N013) { Local0 = 0x1234 Return (ToHexString (Local0)) }
    Method (N014) { Local0 = "123456789ABC" Return (Local0 + 0) }
    Method (N015) { Return (Concatenate (0x01020304, 0x05060708)) }
}
