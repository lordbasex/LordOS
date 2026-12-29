// bt-ssdt.dsl: the Bluetooth device of a Mac for the VM (bluetooth.sh), below QEMU's second serial port: the names, the id
// and the speed the driver looks for, written by LordOS. Each method writes one letter to I/O port 0x620 for bt-chip.py.
DefinitionBlock ("", "SSDT", 2, "LORDOS", "BTMAC", 1)
{
    External (\_SB.PCI0.S08.COM2, DeviceObj)
    Scope (\_SB.PCI0.S08.COM2)
    {
        OperationRegion (DBGP, SystemIO, 0x0620, 1)
        Field (DBGP, ByteAcc, NoLock, Preserve) { DBGB, 8 }
        Device (BLTH)
        {
            Name (_HID, EisaId ("BCM2E7C"))
            Name (_CID, "apple-uart-blth")
            Name (_UID, One)
            Name (_ADR, Zero)
            Method (_STA) { Return (0x0F) }
            Method (_CRS) { Return (Buffer (0x02) { 0x79, 0x00 }) }
            Method (_DSM, 4, Serialized)
            {
                If (Arg0 == ToUUID ("a0b5b7c6-1318-441c-b0c9-fe695eaf949b"))
                {
                    If (Arg2 == Zero) { Return (Buffer (One) { 0x03 }) }
                    Return (Package () {
                        "baud",     Buffer (8) { 0xC0, 0xC6, 0x2D, 0, 0, 0, 0, 0 },
                        "parity",   Buffer (8) { 0, 0, 0, 0, 0, 0, 0, 0 },
                        "dataBits", Buffer (8) { 8, 0, 0, 0, 0, 0, 0, 0 },
                        "stopBits", Buffer (8) { 1, 0, 0, 0, 0, 0, 0, 0 } })
                }
                Return (Zero)
            }
            Method (BTPU, 0, Serialized) { DBGB = 0x55 /* U */  Sleep (10) }
            Method (BTPD, 0, Serialized) { DBGB = 0x44 /* D */  Sleep (10) }
            Method (BTLP, 1, Serialized)
            {
                If (Arg0 == Zero) { DBGB = 0x30 /* 0: BT_WAKE released */ }
                If (Arg0 == One)  { DBGB = 0x31 /* 1: BT_WAKE low */ }
            }
        }
    }
}
