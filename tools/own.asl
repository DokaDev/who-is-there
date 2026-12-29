/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What the tables of QEMU do not have: methods that wait, _PTS, a device that is not there, resources that are
   put together while the method runs. QEMU adds this table to its own (-acpitable). For q35 only. */
DefinitionBlock ("", "SSDT", 2, "WIT", "OWN", 1)
{
    External (\_SB.PCI0, DeviceObj)

    /* The first serial port: what is written there comes out of QEMU without the kernel. */
    OperationRegion (COM1, SystemIO, 0x3F8, 1)
    Field (COM1, ByteAcc, NoLock, WriteAsZeros) { SEND, 8 }

    /* The timer of the PM registers, 3579545 Hz and 24 bits: another clock than the one that the kernel waits
       with. */
    OperationRegion (PMTR, SystemIO, 0x608, 4)
    Field (PMTR, DWordAcc, NoLock, Preserve) { TICK, 24 }

    Method (HEXA, 1, Serialized)
    {
        Name (DIGT, Buffer () { "0123456789ABCDEF" })
        SEND = DerefOf (DIGT [Arg0 & 15])
    }

    /* Letters, then a number with 4 digits. */
    Method (TELL, 2, Serialized)
    {
        ToBuffer (Arg0, Local0)
        Local1 = 0
        While (Local1 < SizeOf (Arg0))
        {
            SEND = DerefOf (Local0 [Local1])
            Local1++
        }
        HEXA (Arg1 >> 12)
        HEXA (Arg1 >> 8)
        HEXA (Arg1 >> 4)
        HEXA (Arg1)
    }

    /* In milliseconds. */
    Method (PASS, 1, NotSerialized)
    {
        Return (((TICK - Arg0) & 0xFFFFFF) / 3580)
    }

    Scope (\_SB.PCI0)
    {
        /* The interrupt line of the host bridge: a byte that the device does not use itself. */
        Device (HOST)
        {
            Name (_ADR, 0)
            OperationRegion (LINE, PCI_Config, 0x3C, 1)
            Field (LINE, ByteAcc, NoLock, Preserve) { ILIN, 8 }
        }
    }

    Method (\_PTS, 1, Serialized)
    {
        TELL (" own state=", Arg0)
        \_SB.PCI0.HOST.ILIN = 0x5A
        TELL (" line=", \_SB.PCI0.HOST.ILIN)
        Local0 = TICK
        Local2 = Timer
        Sleep (200)
        TELL (" slept=", PASS (Local0))
        TELL (" timer=", (Timer - Local2) / 10000)
        Local0 = TICK
        Local1 = 0
        While (Local1 < 500)
        {
            Stall (100)
            Local1++
        }
        TELL (" stalled=", PASS (Local0))
        SEND = 10
    }

    Scope (\_SB)
    {
        /* 15 until _INI has run, 11 afterwards. */
        Device (OWN0)
        {
            Name (_HID, "WIT0000")
            Name (WORK, 15)
            Method (_INI) { WORK = 11 }
            Method (_STA) { Return (WORK) }
        }

        /* Not there: neither its _INI nor its _CRS may be run. */
        Device (OWN1)
        {
            Name (_HID, "WIT0001")
            Method (_STA) { Return (0) }
            Method (_INI) { TELL (" own wrong=", 1) }
            Method (_CRS, 0, Serialized)
            {
                TELL (" own wrong=", 2)
                Return (Buffer () { 0x79, 0 })
            }
        }

        /* A root of PCI only by the second of its _CID, and its buses, 64 to 79, are known only when _CRS has run.
           No device is behind it. */
        Device (OWN2)
        {
            Method (_HID, 0, NotSerialized)
            {
                Local0 = "WIT0002"
                Return (Local0)
            }
            Name (_CID, Package () { "WIT0003", EisaId ("PNP0A03") })
            Method (_CRS, 0, Serialized)
            {
                Name (BUSN, ResourceTemplate ()
                {
                    WordBusNumber (ResourceProducer, MinFixed, MaxFixed, PosDecode, 0, 0, 0, 0, 1, , , RANG)
                })
                CreateWordField (BUSN, RANG._MIN, LOWB)
                CreateWordField (BUSN, RANG._MAX, HIGH)
                CreateWordField (BUSN, RANG._LEN, LENG)
                LOWB = 0x40
                HIGH = LOWB + 15
                LENG = 16
                Return (ConcatenateResTemplate (BUSN, ResourceTemplate ()
                {
                    IO (Decode16, 0x0CF8, 0x0CF8, 1, 8)
                }))
            }
        }

        /* Not there, and so nothing below it is, whatever that says. */
        Device (OWN3)
        {
            Name (_HID, "WIT0004")
            Name (_STA, 0)
            Device (BELO)
            {
                Name (_HID, "WIT0005")
                Method (_STA)
                {
                    TELL (" own wrong=", 3)
                    Return (15)
                }
            }
        }

        /* Bit 3 only: not there itself, but what is below it can be. */
        Device (OWN4)
        {
            Name (_HID, "WIT0006")
            Name (_STA, 8)
            Device (BELO)
            {
                Name (_HID, "WIT0007")
                Name (_STA, 15)
            }
        }

        /* Two places in memory that are no registers of a device: the display of old, below 1 MiB, and ordinary
           memory. The kernel has to refuse both. */
        Device (OWN5)
        {
            Name (_HID, "WIT0008")
            OperationRegion (LOWM, SystemMemory, 0xA0000, 4)
            Field (LOWM, DWordAcc, NoLock, Preserve) { LOWV, 32 }
            Method (_CRS)
            {
                If (LOWV == 0) { Return (Buffer () { 0x79, 0 }) }
                Return (Buffer () { 0x79, 0 })
            }
        }
        Device (OWN6)
        {
            Name (_HID, "WIT0009")
            OperationRegion (ORDM, SystemMemory, 0x1000000, 4)
            Field (ORDM, DWordAcc, NoLock, Preserve) { ORDV, 32 }
            Method (_CRS)
            {
                If (ORDV == 0) { Return (Buffer () { 0x79, 0 }) }
                Return (Buffer () { 0x79, 0 })
            }
        }
    }
}
