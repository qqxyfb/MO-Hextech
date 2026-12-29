using System;
using System.IO;

internal static class UpdateChecks
{
    static void Require(bool ok) { if (!ok) throw new Exception("Update assertion failed"); }

    static void Main(string[] args)
    {
        if (args.Length == 1 && args[0] == "--live")
        {
            var timer = System.Diagnostics.Stopwatch.StartNew();
            var release = ReleaseCheck.Check(ReleaseCheck.Parse("v0.0.0"));
            Require(release != null);
            Console.WriteLine("[PASS] GitHub: " + release.Tag + " " + release.Zip.Name + " in " + timer.ElapsedMilliseconds + "ms");
            return;
        }
        string root = args[0], tag = args[1], hash = args[2], mode = args[3];
        using (var data = File.OpenRead("releases.json"))
        {
            Require(ReleaseCheck.Select(data, ReleaseCheck.Parse("v1.0.0-beta.2")).Tag == tag);
            data.Position = 0;
            Require(ReleaseCheck.Select(data, ReleaseCheck.Parse(tag)) == null);
            Require(ReleaseCheck.Parse(tag) < ReleaseCheck.Parse("v1.0.0"));
            Require(ReleaseCheck.Parse("dev") == null);
        }
        string work = UpdateInstall.NewWorkspace(root);
        File.Copy("fixture.zip", Path.Combine(work, "release.zip"));
        if (mode == "worker" || mode == "console")
        {
            UpdateInstall.StartWorker(work, Path.Combine(root, UpdateInstall.Play), tag, hash, mode == "console");
            return;
        }
        using (var held = File.OpenRead(Path.Combine(root, "SyringeEx.exe")))
        {
            try { UpdateInstall.Install(root, work, tag, hash); }
            catch (InvalidDataException) { Require(mode == "reject"); return; }
            catch (IOException) { Require(mode == "rollback" && Directory.Exists(Path.Combine(work,"backup"))); return; }
        }
        throw new Exception("Unexpected install");
    }
}
