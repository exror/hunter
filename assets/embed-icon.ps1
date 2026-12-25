# Puts an .ico into an .exe as icon group 1, keeping its other resources.
param([Parameter(Mandatory)][string]$Exe, [Parameter(Mandatory)][string]$Icon)
$ErrorActionPreference = 'Stop'
Add-Type @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
public static class IconResource {
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern IntPtr BeginUpdateResource(string file, bool deleteExisting);
    [DllImport("kernel32.dll", SetLastError = true, EntryPoint = "UpdateResourceW")]
    static extern bool UpdateResource(IntPtr h, IntPtr type, IntPtr name, ushort lang, byte[] data, uint size);
    [DllImport("kernel32.dll", SetLastError = true, EntryPoint = "EndUpdateResourceW")]
    static extern bool EndUpdateResource(IntPtr h, bool discard);

    public static void Embed(string exe, byte[] ico) {
        int count = BitConverter.ToUInt16(ico, 4);
        // Group entries match .ico entries, except a 2-byte id replaces the 4-byte offset.
        byte[] group = new byte[6 + 14 * count];
        Array.Copy(ico, group, 6);
        IntPtr h = BeginUpdateResource(exe, false);
        if (h == IntPtr.Zero) throw new Win32Exception();
        bool ok = true;
        for (int i = 0; i < count; i++) {
            int entry = 6 + 16 * i;
            int size = BitConverter.ToInt32(ico, entry + 8), offset = BitConverter.ToInt32(ico, entry + 12);
            byte[] image = new byte[size];
            Array.Copy(ico, offset, image, 0, size);
            Array.Copy(ico, entry, group, 6 + 14 * i, 12);
            BitConverter.GetBytes((ushort)(i + 1)).CopyTo(group, 6 + 14 * i + 12);
            ok = ok && UpdateResource(h, (IntPtr)3, (IntPtr)(i + 1), 0, image, (uint)size);
        }
        ok = ok && UpdateResource(h, (IntPtr)14, (IntPtr)1, 0, group, (uint)group.Length);
        int error = Marshal.GetLastWin32Error();
        if (!EndUpdateResource(h, !ok)) throw new Win32Exception();
        if (!ok) throw new Win32Exception(error);
    }
}
'@
[IconResource]::Embed((Resolve-Path $Exe).Path, [IO.File]::ReadAllBytes((Resolve-Path $Icon).Path))
