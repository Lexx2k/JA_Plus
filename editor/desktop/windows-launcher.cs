using System;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Windows.Forms;

internal static class Launcher
{
    // Each build gets its own cache. Publish only after extraction succeeds.
    private static string Unpack()
    {
        Assembly build = Assembly.GetExecutingAssembly();
        string cache = Path.Combine(Environment.GetEnvironmentVariable("LOCALAPPDATA"),
            "JA+ Editor", build.ManifestModule.ModuleVersionId.ToString("N"));
        string runtime = Path.Combine(cache, "JAPlusEditor.exe");
        if (File.Exists(runtime)) return runtime;

        string stage = cache + "-" + Guid.NewGuid().ToString("N");
        Directory.CreateDirectory(stage);
        try
        {
            using (Stream stream = build.GetManifestResourceStream("editor.zip"))
            using (ZipArchive archive = new ZipArchive(stream))
                archive.ExtractToDirectory(stage);
            File.Move(Path.Combine(stage, "electron.exe"), Path.Combine(stage, "JAPlusEditor.exe"));
            try { Directory.Move(stage, cache); }
            catch (IOException) { if (!File.Exists(runtime)) throw; }
        }
        finally
        {
            if (Directory.Exists(stage)) Directory.Delete(stage, true);
        }
        return runtime;
    }

    [STAThread]
    private static int Main()
    {
        string editorDir = AppDomain.CurrentDomain.BaseDirectory;
        try
        {
            using (Process.Start(new ProcessStartInfo(Unpack())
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
