using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Threading;
using System.Windows.Forms;

internal static class UpdateInstall
{
    internal const string Play = "MO-Hextech-Play.exe";
    internal const string Marker = @"MO-Hextech\update.pending";
    internal const string Restart = "MO_HEXTECH_UPDATED";
    private const string Manifest = "MO-Hextech/SHA256SUMS";
    private const string Worker = "Update.exe";

    internal static bool Idle(string root)
    {
        return new[] { "gamemd.exe", "MentalOmegaClient.exe", @"Resources\clientdx.exe", Launch.Helper, "SyringeEx.exe" }
            .All(p => Launch.CountRunning(root, p) == 0);
    }

    private static void Check(bool ok)
    {
        if (!ok) throw new InvalidDataException("版本、文件清单或路径校验未通过。");
    }

    private static void NoLink(string path)
    {
        Check((File.GetAttributes(path) & FileAttributes.ReparsePoint) == 0);
    }

    internal static string NewWorkspace(string root)
    {
        string home = Path.Combine(root, "MO-Hextech");
        NoLink(home);
        string work = Path.Combine(home, "update-" + Guid.NewGuid().ToString("N"));
        Check(!Directory.Exists(work));
        Directory.CreateDirectory(work);
        NoLink(work);
        return work;
    }

    internal static void Cleanup(string work)
    {
        try
        {
            NoLink(work);
            File.Delete(Path.Combine(work, "release.zip"));
            File.Delete(Path.Combine(work, Worker));
            Directory.Delete(work);
        }
        catch (IOException) { } // Never recursively remove backups or unknown files.
        catch (UnauthorizedAccessException) { }
    }

    internal static void StartWorker(string work, string exe, string tag, string hash, bool console = false)
    {
        string copy = Path.Combine(work, Worker);
        File.Copy(exe, copy);
        var start = new ProcessStartInfo(copy, console ? "--apply-console" : "--apply") {
            WorkingDirectory = work, UseShellExecute = false, RedirectStandardInput = true
        };
        using (var child = Process.Start(start))
        using (var pipe = child.StandardInput)
            pipe.WriteLine("{0} {1} {2}", Process.GetCurrentProcess().Id, tag, hash);
    }

    private static string Hash(string path)
    {
        using (var file = File.OpenRead(path)) return Launch.Digest(file);
    }

    private static void Verify(string folder, bool existing)
    {
        foreach (string name in Package.Paths)
        {
            string path = folder;
            foreach (string part in name.Split('/'))
            {
                path = Path.Combine(path, part);
                NoLink(path);
            }
        }
        var sums = File.ReadAllLines(Path.Combine(folder, Manifest));
        Check(sums.Length == Package.Paths.Length - 1 && sums.All(s => s.Length > 66 && s.Substring(64, 2) == "  "));
        var hashes = sums.ToDictionary(s => s.Substring(66), s => s.Substring(0, 64));
        foreach (string name in Package.Paths.Where(n => n != Manifest))
        {
            Check(hashes.ContainsKey(name));
            if (existing && (name == "HEXCore.ini" || name == "MOExperience.ini")) continue;
            Check(String.Equals(Hash(Path.Combine(folder, name)), hashes[name], StringComparison.OrdinalIgnoreCase));
        }
    }

    internal static void Extract(string work, string stage, string digest, string tag)
    {
        using (var file = File.OpenRead(Path.Combine(work, "release.zip")))
        {
            Check(String.Equals(Launch.Digest(file), digest, StringComparison.OrdinalIgnoreCase));
            file.Position = 0;
            using (var zip = new ZipArchive(file, ZipArchiveMode.Read))
            {
                var remaining = new HashSet<string>(Package.Paths);
                long budget = 256L << 20;
                byte[] buffer = new byte[65536];
                foreach (var entry in zip.Entries)
                {
                    Check(remaining.Remove(entry.FullName));
                    string target = Path.Combine(stage, entry.FullName);
                    Directory.CreateDirectory(Path.GetDirectoryName(target));
                    using (var input = entry.Open())
                    using (var output = new FileStream(target, FileMode.CreateNew, FileAccess.Write))
                    {
                        int count;
                        while ((count = input.Read(buffer, 0, buffer.Length)) > 0)
                        {
                            budget -= count;
                            Check(budget >= 0);
                            output.Write(buffer, 0, count);
                        }
                    }
                }
                Check(remaining.Count == 0);
            }
        }
        Verify(stage, false);
        Check(FileVersionInfo.GetVersionInfo(Path.Combine(stage, Play)).ProductVersion == tag);
    }

    internal static void Install(string root, string work, string tag, string digest)
    {
        string stage = Path.Combine(work, "stage"), backup = Path.Combine(work, "backup");
        Check(!Directory.Exists(stage) && !Directory.Exists(backup));
        Extract(work, stage, digest, tag);
        Verify(root, true);
        Check(Idle(root) && !File.Exists(Path.Combine(root, "HEXCore.dll")) && !File.Exists(Path.Combine(root, "MOExperience.dll")));
        string marker = Path.Combine(root, Marker);
        using (var log = new StreamWriter(new FileStream(marker, FileMode.CreateNew, FileAccess.Write))) log.WriteLine(work);
        var changed = new Stack<string>();
        try
        {
            foreach (var name in Package.Paths.OrderBy(n => n == Play ? 2 : n == Manifest ? 1 : 0))
            {
                string saved = Path.Combine(backup, name);
                Directory.CreateDirectory(Path.GetDirectoryName(saved));
                File.Replace(Path.Combine(stage, name), Path.Combine(root, name), saved);
                changed.Push(name);
            }
            Verify(root, false);
            File.Delete(marker);
        }
        catch
        {
            foreach (string name in changed)
                File.Replace(Path.Combine(backup, name), Path.Combine(root, name), null);
            Verify(root, true);
            File.Delete(marker);
            throw;
        }
        Directory.Delete(stage, true);
    }

    internal static int Apply(bool console)
    {
        var work = new DirectoryInfo(AppDomain.CurrentDomain.BaseDirectory);
        try
        {
            Guid id = Guid.Empty;
            Check(work.Name.StartsWith("update-") && Guid.TryParseExact(work.Name.Substring(7), "N", out id)
                && work.Parent.Name == "MO-Hextech" && Path.GetFileName(Application.ExecutablePath) == Worker);
            NoLink(work.FullName);
            NoLink(work.Parent.FullName);
            string root = work.Parent.Parent.FullName, exe = Path.Combine(root, Play);
            string[] task = Console.ReadLine().Split(' ');
            Check(task.Length == 3 && Hash(exe) == Hash(Application.ExecutablePath));
            var local = ReleaseCheck.Parse(FileVersionInfo.GetVersionInfo(exe).ProductVersion);
            Check(local != null && ReleaseCheck.Parse(task[1]) > local);
            try
            {
                using (var parent = Process.GetProcessById(int.Parse(task[0]))) Check(parent.WaitForExit(15000));
            }
            catch (ArgumentException) { } // Parent already exited.
            bool first;
            using (var guard = new Mutex(false, Launch.MutexName(root), out first))
            {
                Check(first);
                Install(root, work.FullName, task[1], task[2]);
            }
            var start = new ProcessStartInfo(exe, console ? "--console" : "") { WorkingDirectory = root, UseShellExecute = false };
            start.EnvironmentVariables[Restart] = id.ToString("N");
            Process.Start(start).Dispose();
            return 0;
        }
        catch (Exception ex)
        {
            MessageBox.Show("未能完成更新，请检查安装目录和备份。\r\n" + work.FullName + "\r\n" + ex.Message, "MO-Hextech");
            return 11;
        }
    }
}
