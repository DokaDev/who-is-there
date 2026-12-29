/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Values: how they are converted, copied, looked at through references, and what a method leaves behind. */
DefinitionBlock ("", "DSDT", 2, "WHO", "VALUES", 1)
{
    Name (NUMB, 0x1234)
    Name (TEXT, "text")
    Name (BUFF, Buffer (6) { 1, 2, 3 })
    Name (PACK, Package (5) { 1, "two", Buffer () { 3 }, Package () { 4, 5 } })
    Name (NEST, Package () { NUMB, \_SB.DEV0, LATE, "x", PACK })
    Name (LATE, 0x77)
    Device (\_SB.DEV0) { Name (_ADR, 0) Name (VAL0, 6) Method (SEVN) { Return (7) } }
    Alias (NUMB, NUM2)
    Mutex (MUTX, 0)
    Event (EVNT)

    /* Into a name that has a value the new one is converted, into a local it is not. */
    Method (S000) { NUMB = "0x55" Return (NUMB) }
    Method (S001) { NUMB = Buffer () { 1, 2, 3 } Return (NUMB) }
    Method (S002) { TEXT = 0xAB Return (TEXT) }
    Method (S003) { TEXT = Buffer () { 0x41, 0x42 } Return (TEXT) }
    Method (S004) { BUFF = 0x11223344 Return (BUFF) }
    Method (S005) { BUFF = "0123456789" Return (BUFF) }
    Method (S006) { CopyObject ("copied", NUMB) Return (NUMB) }
    Method (S007) { CopyObject (5, NUMB) Local0 = "local" Local0 = 3 Return (Local0) }
    Method (S008) { NUM2 = 0x99 Return (NUMB) }
    Method (S009) { PACK [0] = 8 Return (PACK) }
    Method (S010) { PACK [4] = Package () { 1 } Return (DerefOf (PACK [4])) }
    Method (S011) { Local0 = PACK Local0 [0] = 9 Return (PACK) }
    Method (S012) { BUFF [1] = 0x1FF Return (BUFF) }
    Method (S013) { TEXT = "abcd" TEXT [1] = 0x5A Return (TEXT) }
    Method (N000) { Return (NEST) }
    /* A number or a string in a package is the one that the name has. */
    Method (N001) { NUMB = 0x4321 TEXT = "other" LATE = 0x78 Return (NEST) }
    Method (N002) { Local0 = Package () { NUMB, TEXT } Return (Local0) }
    Method (N003) { Local0 = NEST NUMB = 3 Return (Local0) }
    Method (N004) { NEST [0] = 0x10 NUMB = 4 Return (NEST) }
    Method (N005) { Return (NUMB) }
    Method (N006) { Return (DerefOf (NEST [2]) + SizeOf (NEST)) }
    Method (N007) { Return (Match (NEST, MEQ, LATE, MTR, 0, 0)) }

    /* Numbers. */
    Method (A000)
    {
        Local0 = 0xF0
        Local1 = Package (8) {}
        Local1 [0] = Local0 + 8
        Local1 [1] = Local0 - 0xF1
        Local1 [2] = Local0 * 8
        Local1 [3] = Local0 << 60
        Local1 [4] = Local0 >> 5
        Local1 [5] = Local0 & 0x3C
        Local1 [6] = Local0 | 0x3C
        Local1 [7] = Local0 ^ 0x3C
        Return (Local1)
    }
    Method (A001) { Local1 = 0 Divide (100, 7, Local0, Local1) Return (Local0 | (Local1 << 8)) }
    Method (A002) { Local0 = 100 Return (Local0 % 7) }
    Method (A003) { Local0 = 0 Return (5 / Local0) }
    Method (A004) { Local0 = 0 Return (5 % Local0) }
    Method (A005) { Local0 = 0xF0 Return (FindSetLeftBit (Local0) | (FindSetRightBit (Local0) << 8)) }
    Method (A006) { Local0 = 0x1234 Return (ToBCD (Local0)) }
    Method (A007) { Local0 = 0x1234 Return (FromBCD (Local0)) }
    Method (A008) { Local0 = 5 Return (~Local0) }
    Method (A009) { Local0 = 5 Local0++ Local0++ Local0-- Return (Local0) }
    Method (A010) { Local0 = 0xF0 NAnd (Local0, 0x3C, Local1) NOr (Local0, 0x3C, Local2) Return (Local1 ^ Local2) }
    Method (A012) { Local0 = 70 Return (1 << Local0) }
    Method (A013) { Local0 = "12" Return (Local0 + "0x10") }
    Method (A015) { Local0 = 0xF0 Local1 = 70 Return (Local0 >> Local1) }
    Method (A016) { Local0 = 1234567890123456 Return (ToBCD (Local0)) }
    Method (A014) { Local0 = 0x1234 Return (ToBCD (Local0) + 0) }

    /* Comparisons. */
    Method (M000) { Local0 = 3 Return ((Local0 == 3) | ((Local0 > 3) << 4)) }
    Method (M001) { Local0 = "abc" Return (Local0 < "abd") }
    Method (M002) { Local0 = "abc" Return (Local0 == "abcd") }
    Method (M003) { Local0 = "3" Return (3 == Local0) }
    Method (M004) { Local0 = Buffer () { 1, 2 } Return (Local0 > Buffer () { 1, 1, 1 }) }
    Method (M005) { Local0 = 0 Return (!Local0) }
    Method (M006) { Local0 = 2 Return (Local0 && 0) }
    Method (M007) { Local0 = 2 Return (Local0 || 0) }
    Method (M008) { Local0 = 2 Return ((Local0 >= 2) + (Local0 <= 2) + (Local0 != 2)) }

    /* Conversions that are asked for. */
    Method (V000) { Return (ToInteger ("0x1F")) }
    Method (V001) { Local0 = "123" Return (ToInteger (Local0)) }
    Method (V002) { Local0 = "0xFFz" Return (ToInteger (Local0)) }
    Method (V003) { Local0 = Buffer () { 1, 2, 3 } Return (ToInteger (Local0)) }
    Method (V004) { Return (ToBuffer (0x0102)) }
    Method (V005) { Return (ToBuffer ("ab")) }
    Method (V006) { Return (ToHexString (0xABC)) }
    Method (V007) { Return (ToDecimalString (1234567890123)) }
    Method (V008) { Return (ToString (Buffer () { 0x61, 0x62, 0, 0x63 })) }
    Method (V009) { Return (ToString (Buffer () { 0x61, 0x62, 0x63 }, 2)) }
    Method (V010) { Local0 = "" Return (ToInteger (Local0)) }
    Method (V011) { Local0 = "text" Return (Local0 + 1) }
    Method (V012) { Local0 = Buffer (0) {} Return (ToHexString (Local0)) }
    Method (V014) { Local0 = "123456789ABCDEF01234" Return (Local0 + 0) }
    Method (V013) { Local0 = "99999999999999999999999" Return (ToInteger (Local0)) }

    /* Strings and buffers together. */
    Method (K000) { Return (Concatenate ("ab", "cd")) }
    Method (K001) { Return (Concatenate (Buffer () { 1 }, 0x0203)) }
    Method (K002) { Return (Concatenate ("ab", Buffer () { 1, 2 })) }
    Method (K003) { Return (Mid (Buffer () { 1, 2, 3, 4 }, 1, 9)) }
    Method (K004) { Return (Mid ("abc", 5, 1)) }
    Method (K005) { Return (ConcatenateResTemplate (ResourceTemplate () { IRQNoFlags () { 5 } }, ResourceTemplate () { DMA (Compatibility, NotBusMaster, Transfer8) { 2 } })) }
    Method (K006) { Local0 = "abc" Return (SizeOf (BUFF) | (SizeOf (Local0) << 8) | (SizeOf (PACK) << 16)) }

    /* What kind something is. */
    Method (T000) { Return (ObjectType (NUMB) | (ObjectType (TEXT) << 4) | (ObjectType (BUFF) << 8) | (ObjectType (PACK) << 12)) }
    Method (T001) { Return (ObjectType (\_SB.DEV0) | (ObjectType (T000) << 4) | (ObjectType (MUTX) << 8) | (ObjectType (EVNT) << 12)) }
    Method (T002) { Return (ObjectType (Local0)) }
    Method (T003) { Local0 = RefOf (NUMB) Return (ObjectType (Local0)) }
    Method (T004) { Return (ObjectType (PACK [3])) }
    Method (T005) { Return (ObjectType (BUFF [3])) }

    /* References. */
    Method (R000) { Local0 = RefOf (LATE) Local0 = 5 Return (LATE) }
    Method (R001) { Local0 = RefOf (LATE) Return (DerefOf (Local0)) }
    Method (R002) { Local0 = "\\_SB.DEV0.VAL0" Return (DerefOf (Local0)) }
    Method (R003) { Local0 = "\\_SB.DEV0.NONE" Return (DerefOf (Local0)) }
    Method (R004) { If (CondRefOf (NOPE)) { Return (1) } Return (2) }
    Method (R005) { If (CondRefOf (LATE, Local0)) { Return (DerefOf (Local0)) } Return (2) }
    Method (R006) { Local0 = PACK [3] Local1 = DerefOf (Local0) Return (Local1) }
    Method (R007) { Return (DerefOf (PACK [9])) }
    Method (R008) { Local0 = BUFF [0] Local0 ++ Return (BUFF) }
    Method (WRIT, 1) { Arg0 = 0x42 }
    Method (R009) { WRIT (RefOf (LATE)) Return (LATE) }
    Method (R010) { Local0 = 1 WRIT (RefOf (Local0)) Return (Local0) }
    Method (R011) { Local0 = 1 WRIT (Local0) Return (Local0) }
    Method (CHNG, 1) { Arg0 [0] = 0x43 }
    Method (R012) { Local0 = Package () { 1, 2 } CHNG (Local0) Return (Local0) }
    Method (R013) { Local0 = Buffer () { 1, 2 } CHNG (Local0) Return (Local0) }

    Method (S015) { Local0 = PACK DerefOf (Local0 [3]) [0] = 0x45 Return (PACK) }
    Method (S016) { Local0 = PACK DerefOf (Local0 [3]) [0] = 0x46 Return (Local0) }
    Method (S014) { Local0 = Buffer (2) {} Local2 = 2 Local1 = Local0 [Local2] Return (1) }
    /* Through a reference in an argument nothing is converted either. */
    Method (SETT, 1) { Arg0 = "text" Return (3) }
    Method (R014) { NUMB = 1 SETT (RefOf (NUMB)) Return (NUMB) }
    /* A reference in a local is not one in an argument, wherever the call is made. */
    Method (R015) { NUMB = 1 Local0 = RefOf (NUMB) Local1 = 1 + SETT (RefOf (Local0)) Return (Local0) }
    Method (R016) { Return (NUMB) }

    /* A name that a method made, while the method still runs: from a call in a call that has names of its own. */
    Method (SETU, 1, Serialized) { Name (OWN0, 1) SETT (Arg0) Return (OWN0) }
    Method (R017, 0, Serialized) { Name (MADE, 5) Local0 = SETU (RefOf (MADE)) Return (MADE) }
    Method (GETT, 2) { If (Arg1) { Return (GETT (Arg0, Arg1 - 1)) } Return (DerefOf (Arg0)) }
    Method (R018, 0, Serialized) { Name (MADE, 5) Local3 = 6 Return (GETT (RefOf (MADE), 3) | (GETT (RefOf (Local3), 3) << 4)) }

    /* Calls and what goes on around them. */
    Method (ADDS, 3) { Return (Arg0 + Arg1 * Arg2) }
    Method (P000) { Return (ADDS (1, ADDS (2, 3, 4), 5)) }
    Method (FACT, 1) { If (Arg0 < 2) { Return (1) } Return (Arg0 * FACT (Arg0 - 1)) }
    Method (P001) { Return (FACT (15)) }
    Method (P002) { NUMB = 1 }
    Method (P003) { Return (P002 ()) }
    Method (P004) { Return (Local3) }
    Method (P005, 0, Serialized) { Name (MADE, 5) MADE++ Return (MADE) }
    Method (P006) { Return (P005 () + P005 ()) }
    Method (P007) { Local0 = 0 While (1) { Local0++ If (Local0 == 3) { Continue } If (Local0 > 6) { Break } Local1 = Local0 } Return (Local1 | (Local0 << 4)) }
    Method (P008) { Local0 = 0 For (Local1 = 0, Local1 < 5, Local1++) { Local0 += Local1 } Return (Local0) }
    Method (P009) { While (1) { While (1) { Return (4) } } }
    Method (P010) { If (0) { Return (1) } ElseIf (1) { Return (2) } Else { Return (3) } }
    Method (P011) { Acquire (MUTX, 0xFFFF) Local0 = Acquire (MUTX, 0) Release (MUTX) Release (MUTX) Return (Local0) }
    Method (P012) { Signal (EVNT) Local0 = Wait (EVNT, 0) Return (Local0 | (Wait (EVNT, 0) << 1)) }
    Method (P023) { Signal (EVNT) Signal (EVNT) Reset (EVNT) Return (Wait (EVNT, 1)) }
    Method (P013) { Return (\_SB.DEV0.SEVN ()) }
    Method (P014) { Notify (\_SB.DEV0, 0x80) Stall (1) Sleep (1) Return (_OSI ("Windows 2009") & 0xFF) }
    Method (P015) { Return (_OSI ("Something Else")) }
    Method (P024) { Return (_OSI ("Windows 20")) }
    Method (P016) { Return (_OSI (3)) }
    Method (P017) { Return (Package (3) { NUMB, SEVN, "a" }) }
    Method (P018) { Local0 = 3 Return (Package (Local0) { 1 }) }
    Method (P019) { Return (Buffer (Local0 = 3) { 1 }) }
    Method (P020) { Return (_REV) }
    Method (P021) { Return (_OS) }
    Method (P022) { Return (NOTH) }
}
