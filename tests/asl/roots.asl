/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Roots of PCI that are certain and that are not. What the reader has to say about them is in roots.txt. */
DefinitionBlock("", "DSDT", 2, "WHO", "ROOTS", 1)
{
    Name(FLAG, 0)
    Name(\_S5, Package() {0, 0, 0, 0})
    Scope(\_SB) {
        /* Everything is a constant. */
        Device(RTA0) {
            Name(_HID, EisaId("PNP0A08"))
            Name(_SEG, 1)
            Name(_BBN, 0x20)
        }
        /* Only a package in _CID says so. */
        Device(RTA1) {
            Name(_HID, "WHO0001")
            Name(_CID, Package() {"WHO0002", EisaId("PNP0A03")})
            Name(_BBN, 0x40)
        }
        /* The bus is below an If, whether or not that is run. */
        Device(RTB0) {
            Name(_HID, EisaId("PNP0A08"))
            If (LEqual(FLAG, 0)) {Name(_BBN, 0x50)}
        }
        Device(RTB1) {
            Name(_HID, EisaId("PNP0A08"))
            If (LEqual(FLAG, 1)) {Name(_SEG, 2)}
            Name(_BBN, 0x60)
        }
        Device(RTB2) {
            Name(_HID, EisaId("PNP0A08"))
            Name(_BBN, 0x70)
            If (LEqual(FLAG, 1)) {
                Name(_CRS, ResourceTemplate() {
                    WordBusNumber(ResourceProducer, MinFixed, MaxFixed, PosDecode, 0, 0x71, 0x7f, 0, 0xf)
                })
            }
        }
        /* Whether it is one at all is below an If. */
        Device(RTC0) {
            Name(_ADR, 1)
            If (LEqual(FLAG, 1)) {Name(_HID, EisaId("PNP0A03"))}
        }
        Device(RTC1) {
            Name(_HID, "WHO0001")
            If (LEqual(FLAG, 1)) {Name(_CID, EisaId("PNP0A03"))}
        }
        /* _CID is certain, so _HID does not matter. */
        Device(RTC2) {
            If (LEqual(FLAG, 1)) {Name(_HID, EisaId("PNP0A08"))}
            Name(_CID, EisaId("PNP0A03"))
        }
        /* Changed while the table is loaded. */
        Device(RTD0) {
            Name(_HID, "PNP0A08")
            Store("WHO0003", _HID)
        }
        Device(RTD1) {
            Name(_HID, EisaId("PNP0A08"))
            Name(_BBN, 0x80)
            If (LEqual(FLAG, 0)) {Store(0x90, _BBN)}
        }
        Device(RTD2) {
            Name(_HID, EisaId("PNP0A08"))
            Name(_BBN, 0xa0)
            Increment(_BBN)
        }
        /* Only read, so still certain. */
        Device(RTD3) {
            Name(_HID, EisaId("PNP0A08"))
            Name(_BBN, 0xb0)
            Store(_BBN, FLAG)
            Store(0, FLAG)
        }
        /* The whole device is below an If, and a method instead of a constant. */
        If (LEqual(FLAG, 0)) {Device(RTE0) {Name(_HID, EisaId("PNP0A08"))}}
        Device(RTE1) {Method(_HID) {If (FLAG) {Return(1)} Return(EisaId("PNP0A08"))}}
        Device(RTE2) {
            Name(_HID, EisaId("PNP0A08"))
            Method(_BBN) {Return(0xe0)}
            Method(_SEG) {Return(FLAG)}
        }
    }
}
