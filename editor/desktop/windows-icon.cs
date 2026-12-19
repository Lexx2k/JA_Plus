using System;
using System.ComponentModel;
using System.IO;
using System.Runtime.InteropServices;

public static class EditorWindowsIcon
{
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr BeginUpdateResource(string fileName, bool removeResources);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool UpdateResource(IntPtr update, IntPtr type, IntPtr name,
        ushort language, byte[] data, uint length);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool EndUpdateResource(IntPtr update, bool discard);

    public static void Set(string executable, string iconPath)
    {
        byte[] icon = File.ReadAllBytes(iconPath);
        ushort count = BitConverter.ToUInt16(icon, 4);
        IntPtr update = BeginUpdateResource(executable, false);
        if (update == IntPtr.Zero)
            throw new Win32Exception();

        bool complete = false;
        try
        {
            // The PE group uses the ICO directory layout with resource IDs in place of offsets.
            byte[] group = new byte[6 + count * 14];
            Buffer.BlockCopy(icon, 0, group, 0, 6);
            for (int i = 0; i < count; i++)
            {
                int entry = 6 + i * 16;
                int groupEntry = 6 + i * 14;
                ushort id = (ushort)(20000 + i);
                byte[] image = new byte[BitConverter.ToInt32(icon, entry + 8)];
                Buffer.BlockCopy(icon, BitConverter.ToInt32(icon, entry + 12), image, 0, image.Length);
                Buffer.BlockCopy(icon, entry, group, groupEntry, 12);
                Buffer.BlockCopy(BitConverter.GetBytes(id), 0, group, groupEntry + 12, 2);
                Write(update, 3, id, image); // RT_ICON
            }
            Write(update, 14, 1, group); // Electron's RT_GROUP_ICON
            complete = true;
        }
        finally
        {
            if (!EndUpdateResource(update, !complete) && complete)
                throw new Win32Exception();
        }
    }

    private static void Write(IntPtr update, int type, int id, byte[] data)
    {
        // The stock Electron icon uses en-US (1033).
        if (!UpdateResource(update, new IntPtr(type), new IntPtr(id), 1033, data, (uint)data.Length))
            throw new Win32Exception();
    }
}
