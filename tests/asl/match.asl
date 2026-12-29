/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Match, and conversions of what is given to an operator. */
DefinitionBlock("", "DSDT", 1, "WHO", "MATCH", 1)
{
    Name(NDID, 0)
    Name(NGEN, 0)
    Method(SWIT, 0, Serialized) {
        Switch (ToInteger(NDID)) {
            Case (Package () {0x1C8D, 0x1C91, 0x1D13}) {NGEN = 0x11}
            Case (Package () {5, 6}) {NGEN = 0x12}
            Default {NGEN = 0x13}
        }
        Return (NGEN)
    }
    Method(MAT0) {Return (Match(Package () {1, 2, 3}, MEQ, 2, MTR, 0, 0))}
    Method(MAT1) {Return (Match(Package () {1, 2, 3}, MEQ, 7, MTR, 0, 0))}
    Method(MAT2) {Return (Match(Package () {1, 2, 3}, MEQ, 7, MTR, 0, 0) != Ones)}
    Method(MAT3) {Return (Match(Package () {1, 5, 9, 12}, MGT, 2, MLT, 10, 2))}
    Method(MAT4) {Return (Match(Package () {1, 5, 9, 12}, MGE, 9, MTR, 10, 0))}
    Method(MAT5) {Return (Match(Package () {1, 5, 9, 12}, MLE, 0, MTR, 10, 0))}
    Method(MAT6) {Return (Match(Package () {"A", 5, Buffer(){9}, "C"}, MEQ, "C", MTR, 10, 0))}
    Method(MAT7) {Return (Match(Package () {"A", 5, Buffer(){9}, "C"}, MEQ, 9, MTR, 10, 0))}
    Method(RDER, 1) {Return (DerefOf(Arg0))}
    Name(NUMB, 77)
    Method(DER0) {Return (RDER(RefOf(NUMB)))}
    Method(CON0) {Return (Concatenate("E = ", NUMB))}
    Method(CON1) {Return (Concatenate(0x1234, NUMB))}
    Method(CON2) {Return (Concatenate(Buffer(){1,2}, "ab"))}
    Method(MID0) {Return (Mid("abcdef", 2, 3))}
    Method(MID1) {Return (Mid(0x12345678, 2, 3))}
    Method(TOH0) {Return (ToHexString(NUMB))}
    Method(TOH1) {Return (ToHexString(Buffer(){1,2,0xfe}))}
    Method(TOD1) {Return (ToDecimalString(Buffer(){1,2,0xfe}))}
}
