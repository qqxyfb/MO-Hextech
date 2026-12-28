using System;
using System.IO;

internal static class LauncherChecks
{
    private static string root = AppDomain.CurrentDomain.BaseDirectory;

    private static void Expect(int code, params string[] args)
    {
        string detail;
        int actual = Launch.Run(root, args, _ => false, _ => {}, out detail);
        if (actual != code) throw new Exception("Expected " + code + ", got " + actual + " " + detail);
    }

    public static void Main()
    {
        if (!Launch.RequiresAdmin("~ HIGHDPIAWARE  runasadmin") ||
            Launch.RequiresAdmin(null) || Launch.RequiresAdmin("~ NOTRUNASADMIN"))
            throw new Exception("Invalid compatibility flag detection");
        using (var client = System.Diagnostics.Process.GetCurrentProcess())
        using (var observer = new BridgeStatus(client))
        using (var sender = new BridgeStatus(client))
        {
            if (observer.Wait(client, 5) != 13) throw new Exception("premature success");
            sender.Publish(false);
            if (observer.Wait(client, 5) != 5) throw new Exception("bridge failure ignored");
        }
        Expect(10, "-invalid");
        Expect(10, "-Attach", "-Attach");
        Expect(3, "-Attach");
        var path = Path.Combine(root, @"Resources\ClientDefinitions.ini");
        const string setting = "[Settings]\r\nGameLauncherExecutableName=";
        string oldEntry = Path.Combine(root, "MO-Hextech-Play.cmd");
        File.WriteAllText(oldEntry, "custom");
        foreach (var name in new[] { "Syringe.exe", "SyringeEx.exe", "\"SYRINGEEX.EXE\" ; local" })
        {
            File.WriteAllText(path, setting + name + "\r\n");
            Expect(0);
        }
        if (File.ReadAllText(oldEntry) != "custom") throw new Exception("Old script modified");
        foreach (var name in new[] { "Other.exe", @"..\SyringeEx.exe", "SyringeEx.exe.bak" })
        {
            File.WriteAllText(path, setting + name + "\r\n");
            Expect(14);
        }
        File.WriteAllText(path, setting + "\r\n");
        Expect(11);
        File.WriteAllText(path, setting + "SyringeEx.exe\r\n");
        string syringe = Path.Combine(root, "SyringeEx.exe");
        var original = File.ReadAllBytes(syringe);
        File.AppendAllText(syringe, "mixed version");
        Expect(11);
        File.WriteAllBytes(syringe, original);
        File.Delete(oldEntry);
        var legacy = Path.Combine(root, "HEXCore.dll");
        File.WriteAllText(legacy, "legacy");
        Expect(11);
        File.Delete(legacy);
        var plugin = Path.Combine(root, "MOExperience.syx");
        File.AppendAllText(plugin, "mixed version");
        Expect(11);
        File.Delete(plugin);
        Expect(2);
        Console.WriteLine("[PASS] CLI, attach, mixed installation, legacy, modified and missing files");
    }
}
