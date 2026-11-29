// FreeFlow Launchpad for Windows: double-click launcher. Registers the app folder next to this EXE with Windows
// (needs Developer Mode, once) and starts it. Nothing outside this folder is changed except that registration.
using System;
using System.Diagnostics;
using System.IO;
using System.Windows.Forms;

static class FreeFlowLauncher
{
    const string Aumid = "FreeFlow.Launchpad_fcyj9n61g9ycw!FreeFlowLaunchpad";

    static string Run(string file, string args, out int code)
    {
        var info = new ProcessStartInfo(file, args) { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true };
        using (var p = Process.Start(info))
        {
            string text = p.StandardOutput.ReadToEnd() + p.StandardError.ReadToEnd();
            p.WaitForExit();
            code = p.ExitCode;
            return text;
        }
    }

    [STAThread]
    static int Main()
    {
        string here = AppDomain.CurrentDomain.BaseDirectory;
        string manifest = Path.Combine(here, "app", "AppxManifest.xml");
        if (!File.Exists(manifest))
        {
            MessageBox.Show("The 'app' folder next to this program is missing. Keep FreeFlow Launchpad.exe and the app folder together.", "FreeFlow Launchpad");
            return 1;
        }
        int code;
        // Is this exact copy already the registered one?
        string location = Run("powershell.exe", "-NoProfile -ExecutionPolicy Bypass -Command \"(Get-AppxPackage -Name FreeFlow.Launchpad | Select -First 1).InstallLocation\"", out code).Trim();
        string wanted = Path.GetFullPath(Path.Combine(here, "app")).TrimEnd('\\');
        if (!string.Equals(location.TrimEnd('\\'), wanted, StringComparison.OrdinalIgnoreCase))
        {
            string log = Run("powershell.exe", "-NoProfile -ExecutionPolicy Bypass -Command \"Add-AppxPackage -Register '" + manifest.Replace("'", "''") + "' -ForceUpdateFromAnyVersion\"", out code);
            if (code != 0)
            {
                MessageBox.Show("Windows would not register the app.\n\nTurn on Developer Mode (Settings > System > For developers, or Privacy & security > For developers), then start this program again.\n\n" + log, "FreeFlow Launchpad");
                return 2;
            }
        }
        Process.Start(new ProcessStartInfo("explorer.exe", "shell:AppsFolder\\" + Aumid) { UseShellExecute = false });
        return 0;
    }
}
