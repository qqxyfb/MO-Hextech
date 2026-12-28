// The simulated helper checks its working directory. No game processes are started.
using System;
using System.IO;
using System.Threading;

internal static class LauncherFixture
{
    static int Main(string[] args)
    {
        string root = Path.GetFullPath(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, @"..\.."));
        if (root != Directory.GetCurrentDirectory()) return 98;
        File.WriteAllText("fixture.started", String.Join(" ", args));
        for (int i = 0; i < 200 && !File.Exists("fixture.done"); ++i) Thread.Sleep(50);
        if (!File.Exists("fixture.done")) return 97;
        return args.Length == 0 ? 0 : 99;
    }
}
