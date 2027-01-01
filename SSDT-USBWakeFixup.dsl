DefinitionBlock ("", "SSDT", 2, "USBFIX", "WAKEFIX", 0x00000001)
{
    External (\_SB.USBX, DeviceObj)

    Scope (\_SB.USBX)
    {
        Name (_HID, "PNP0D10")
        Name (_UID, "WAKE")
    }
}
