/* SPDX-License-Identifier: GPL-2.0-or-later */
/* A Return at the level of a table ends the table: the names behind it are not there. */
DefinitionBlock ("", "DSDT", 2, "WHO", "RETURN", 1)
{
    Name (AAA0, 0)
    Scope (\_SB) { Name (AAA1, 1) If (One) { Name (AAA2, 2) Return (One) } Name (AAA3, 3) }
    Name (AAA4, 4)
    Device (\_SB.DEV0) { Name (AAA5, 5) Return (One) Name (AAA6, 6) }
    Name (AAA7, 7)
    If (One) { Name (AAA8, 8) Return (One) Name (AAA9, 9) }
    Name (AAAA, 10)
}
