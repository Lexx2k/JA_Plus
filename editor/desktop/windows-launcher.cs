using System;
using System.Diagnostics;
using System.IO;
using System.Windows.Forms;

internal static class Launcher
{
    [STAThread]
    private static int Main()
    {
        string editorDir = AppDomain.CurrentDomain.BaseDirectory;
        string runtime = Path.Combine(editorDir, "desktop", "electron-runtime", "JAPlusEditor.exe");
        try
        {
            if (!File.Exists(runtime))
                throw new FileNotFoundException("The Electron runtime is missing from desktop\\electron-runtime.");

            using (Process.Start(new ProcessStartInfo(runtime)
            {
                WorkingDirectory = editorDir,
                UseShellExecute = false,
                CreateNoWindow = true
            }))
            {
            }
            return 0;
        }
        catch (Exception error)
        {
            MessageBox.Show(error.Message, "JA+ Editor", MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
    }
}
