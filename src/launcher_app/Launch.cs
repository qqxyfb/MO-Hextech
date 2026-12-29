using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Security.Principal;
using System.Text;
using Microsoft.Win32;

internal static class Launch
{
    internal const string Bridge = @"MO-Hextech\Bridge";
    internal const string Helper = Bridge + @"\HEX.LauncherInjector.exe";
    internal const string Manifest = @"MO-Hextech\SHA256SUMS";
    private static readonly string[] Binaries = {
        "MO-Hextech-Play.exe", Helper, Bridge + @"\HEX.Bootstrap.x64.dll", Bridge + @"\HEX.SkirmishBridge.dll",
        Bridge + @"\0Harmony.dll", "SyringeEx.exe", "HEXCore.syx", "MOExperience.syx"
    };
    private static readonly string[] Dependencies = {
        "gamemd.exe", @"Resources\clientdx.exe", @"Resources\ClientDefinitions.ini",
        "Ares.dll", "cncnet5.dll", "cncnet5mo.dll", "HEXCore.ini", "HEXCore.mix",
        "MOExperience.ini", @"MOExperienceResources\zh-CN.ini", @"MOExperienceResources\en-US.ini", Manifest
    };

    internal static string Message(int code)
    {
        switch (code)
        {
            case 2: return "安装不完整，请核对下列文件并重新解压完整的同版插件包。";
            case 3: return "没有找到本目录的 DirectX 客户端。请先打开客户端，或直接双击启动器。";
            case 4: return "未能连接 DirectX 客户端。若客户端已打开但大厅缺少海克斯选项，请检查双方运行权限是否一致。";
            case 5: return "桥接初始化失败或客户端已退出。请查看桥接日志并确认客户端版本。";
            case 6: return "无法启动官方客户端。请检查文件、系统兼容性设置及双方运行权限。";
            case 10: return "只支持双击启动，或使用 -Attach 连接本目录的客户端。";
            case 11: return "安装目录异常。请检查冲突文件或使用干净的游戏目录。";
            case 12: return "已有启动任务或对局正在运行，请稍后再试。";
            case 13: return "客户端可能已打开，但尚未确认面板就绪。请检查大厅选项与桥接日志。";
            case 15: return "客户端要求管理员权限，请让启动器与客户端使用相同权限。";
            default: return "启动未完成，请检查目录权限和日志。";
        }
    }

    internal static bool RequiresAdmin(string flags)
    {
        return (flags ?? "").Split((char[])null, StringSplitOptions.RemoveEmptyEntries)
            .Contains("RUNASADMIN", StringComparer.OrdinalIgnoreCase);
    }

    private static string PermissionConflict(string root, bool attach)
    {
        using (var user = WindowsIdentity.GetCurrent())
            if (new WindowsPrincipal(user).IsInRole(WindowsBuiltInRole.Administrator)) return null;

        const string layers = @"SOFTWARE\Microsoft\Windows NT\CurrentVersion\AppCompatFlags\Layers";
        foreach (var hive in new[] { Registry.CurrentUser, Registry.LocalMachine })
        {
            try
            {
                using (var key = hive.OpenSubKey(layers))
                {
                    if (key == null) continue;
                    foreach (var file in new[] { @"Resources\clientdx.exe", "MentalOmegaClient.exe" })
                    {
                        if (attach && file == "MentalOmegaClient.exe") continue;
                        if (RequiresAdmin(key.GetValue(Path.Combine(root, file)) as string)) return file;
                    }
                }
            }
            catch (UnauthorizedAccessException) { }
            catch (System.Security.SecurityException) { }
        }
        return null;
    }

    internal static string Digest(Stream stream)
    {
        using (var sha = SHA256.Create())
            return BitConverter.ToString(sha.ComputeHash(stream)).Replace("-", "");
    }

    internal static string MutexName(string root)
    {
        using (var path = new MemoryStream(Encoding.UTF8.GetBytes(Path.GetFullPath(root).TrimEnd('\\').ToUpperInvariant())))
            return @"Local\MO-Hextech.Start." + Digest(path);
    }

    internal static int CountRunning(string root, string relative)
    {
        string path = Path.GetFullPath(Path.Combine(root, relative));
        int count = 0;
        foreach (var p in Process.GetProcessesByName(Path.GetFileNameWithoutExtension(relative)))
        {
            using (p)
            {
                try
                {
                    if (!p.HasExited && String.Equals(Path.GetFullPath(p.MainModule.FileName), path,
                        StringComparison.OrdinalIgnoreCase)) count++;
                }
                catch (InvalidOperationException) { if (!p.HasExited) throw; }
            }
        }
        return count;
    }

    // Only compare fixed paths. Never execute or open a path supplied by the checksum file.
    private static void Verify(string root)
    {
        var hashes = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        foreach (string line in File.ReadAllLines(Path.Combine(root, Manifest)))
        {
            if (line.Length <= 66 || line.Substring(64, 2) != "  ")
                throw new InvalidDataException("SHA256SUMS 格式错误");
            hashes.Add(line.Substring(66).Replace('/', '\\'), line.Substring(0, 64));
        }
        foreach (string file in Binaries)
        {
            string expected;
            using (var stream = File.OpenRead(Path.Combine(root, file)))
                if (!hashes.TryGetValue(file, out expected) ||
                    !String.Equals(expected, Digest(stream), StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException("文件缺少校验记录或版本不一致\r\n" + file);
        }
    }

    internal static int Run(string root, string[] args, Func<string,bool> confirm, Action<string> progress,
                            out string detail, Func<bool> update = null)
    {
        detail = "";
        bool attach = args.Length == 1 && String.Equals(args[0], "-Attach", StringComparison.OrdinalIgnoreCase);
        if (args.Length != 0 && !attach) return 10;
        try
        {
            var required = Dependencies.Concat(Binaries);
            if (!attach) required = required.Concat(new[] { "MentalOmegaClient.exe" });
            var missing = required.Where(f => !File.Exists(Path.Combine(root, f))).ToArray();
            if (missing.Length != 0) { detail = String.Join("\r\n", missing); return 2; }
            if (Path.Combine(root, Helper).Length >= 260) throw new IOException("游戏目录路径过长，请使用较短的安装路径。");
            foreach (string name in new[] { "MOExperience.dll", "HEXCore.dll" })
                if (File.Exists(Path.Combine(root, name))) throw new IOException("发现旧版插件 " + name);
            Verify(root);
            string conflict = PermissionConflict(root, attach);
            if (conflict != null)
            {
                detail = conflict + "\r\n可保留客户端设置。在“启动器属性 → 兼容性”中选择“以管理员身份运行此程序”，保存后重新双击启动器。";
                return 15;
            }
            if (CountRunning(root, "gamemd.exe") > 0 || CountRunning(root, Helper) > 0) return 12;
            int clients = CountRunning(root, @"Resources\clientdx.exe");
            if (clients > 1) throw new IOException("本目录有多个客户端，请先关闭多余窗口。");
            if (attach && clients == 0) return 3;
            if (!attach && clients == 1)
            {
                if (!confirm("本目录的客户端已经打开。要连接此客户端并启用海克斯面板吗？")) return 14;
                attach = true;
            }

            string definitions = Path.Combine(root, @"Resources\ClientDefinitions.ini");
            var names = File.ReadLines(definitions).Select(l => l.Split(';')[0].Split(new[] { '=' }, 2))
                .Where(kv => kv.Length == 2 && kv[0].Trim().Equals("GameLauncherExecutableName", StringComparison.OrdinalIgnoreCase))
                .Select(kv => kv[1].Trim().Trim('"')).ToArray();
            if (names.Length != 1 || String.IsNullOrWhiteSpace(names[0]))
                throw new IOException("无法确认 ClientDefinitions.ini 中的启动程序。");
            // Verify already checked the bundled SyringeEx.exe. Only accept its bare file name.
            if (!names[0].Equals("Syringe.exe", StringComparison.OrdinalIgnoreCase) &&
                !names[0].Equals("SyringeEx.exe", StringComparison.OrdinalIgnoreCase) &&
                !confirm("此目录使用其他启动程序 " + names[0] + "。\r\n\r\n仍要启动海克斯吗？")) return 14;
            if (!attach && update != null && update()) return 0;
            progress(attach ? "正在连接已打开的客户端…" : "正在启动心灵终结客户端…");
            var start = new ProcessStartInfo {
                FileName = Path.Combine(root, Helper), WorkingDirectory = root,
                Arguments = attach ? "-Attach" : "", UseShellExecute = false, CreateNoWindow = true
            };
            using (var helper = Process.Start(start))
            {
                if (!helper.WaitForExit(1200)) progress("正在连接… 参数位于遭遇战或联机大厅的游戏选项区");
                if (!helper.WaitForExit(80000)) return 13;
                return helper.ExitCode;
            }
        }
        catch (System.ComponentModel.Win32Exception ex)
        {
            detail = "Windows " + ex.NativeErrorCode + " · " + ex.Message;
            return ex.NativeErrorCode == 5 || ex.NativeErrorCode == 740 ? 6 : 11;
        }
        catch (Exception ex) { detail = ex.Message; return 11; }
    }
}
