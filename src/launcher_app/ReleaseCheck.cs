using System;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Net;
using System.Runtime.Serialization;
using System.Runtime.Serialization.Json;
using System.Text.RegularExpressions;
using System.Threading.Tasks;

[DataContract]
internal sealed class ReleaseCheck
{
    private const string Api = "https://api.github.com/repos/qqxyfb/MO-Hextech/releases?per_page=20";
    private const string Downloads = "https://github.com/qqxyfb/MO-Hextech/releases/download/";
    private const int MaxSize = 128 * 1024 * 1024;
    [DataMember(Name="tag_name")] internal string Tag;
    [DataMember(Name="draft")] private bool draft;
    [DataMember(Name="body")] private string body;
    [DataMember(Name="assets")] private Asset[] assets;
    internal Asset Zip;

    [DataContract]
    internal sealed class Asset
    {
        [DataMember(Name="name")] internal string Name;
        [DataMember(Name="browser_download_url")] internal string Url;
        [DataMember(Name="size")] internal long Size;
        [DataMember(Name="digest")] internal string Digest;
    }

    internal static Version Parse(string tag)
    {
        const string n = "(0|[1-9][0-9]{0,7})";
        var m = Regex.Match(tag ?? "", @"\Av" + n + @"\." + n + @"\." + n + "(?:-beta\\." + n + @")?\z");
        if (!m.Success) return null;
        return new Version(int.Parse(m.Groups[1].Value), int.Parse(m.Groups[2].Value),
            int.Parse(m.Groups[3].Value), m.Groups[4].Success ? int.Parse(m.Groups[4].Value) : int.MaxValue);
    }

    internal static ReleaseCheck Select(Stream json, Version current)
    {
        var reader = new DataContractJsonSerializer(typeof(ReleaseCheck[]));
        ReleaseCheck best = null;
        foreach (var item in (ReleaseCheck[])reader.ReadObject(json))
        {
            if (item == null || item.draft || item.assets == null) continue;
            var version = Parse(item.Tag);
            if (version == null || version <= current) continue;
            item.Zip = item.assets.FirstOrDefault(a => a != null && a.Size > 0 && a.Size <= MaxSize &&
                (a.Name == "MO-Hextech-" + item.Tag + ".zip" || a.Name == "MO-Hextech.zip") &&
                a.Url == Downloads + item.Tag + "/" + a.Name &&
                Regex.IsMatch(a.Digest ?? "", @"\Asha256:[a-fA-F0-9]{64}\z"));
            if (item.Zip == null) continue;
            best = item;
            current = version;
        }
        return best;
    }

    private static void Fetch(string url, Stream output, long limit, Action<long> progress)
    {
        var request = (HttpWebRequest)WebRequest.Create(url);
        request.UserAgent = "MO-Hextech-Launcher";
        request.Timeout = 10000;
        request.ReadWriteTimeout = progress == null ? 10000 : 30000;
        using (var response = (HttpWebResponse)request.GetResponse())
        using (var input = response.GetResponseStream())
        {
            if (response.StatusCode != HttpStatusCode.OK || response.ResponseUri.Scheme != "https")
                throw new InvalidDataException();
            byte[] buffer = new byte[65536];
            int count;
            while ((count = input.Read(buffer, 0, buffer.Length)) > 0)
            {
                if (output.Position + count > limit) throw new InvalidDataException();
                output.Write(buffer, 0, count);
                if (progress != null) progress(output.Position);
            }
        }
    }

    private static ReleaseCheck Query(Version current)
    {
        ServicePointManager.SecurityProtocol |= SecurityProtocolType.Tls12;
        using (var data = new MemoryStream())
        {
            Fetch(Api, data, 2097152, null);
            data.Position = 0;
            return Select(data, current);
        }
    }

    internal static ReleaseCheck Check(Version current)
    {
        // DNS and system proxy discovery can outlive HttpWebRequest.Timeout. Never wait on them past budget.
        var task = Task.Run(() => {
            try { return Query(current); }
            catch (Exception) { return null; }
        });
        return task.Wait(4000) ? task.Result : null;
    }

    internal static bool Offer(string root, Func<string,bool> confirm, Action<string> status, Func<bool> cancelled, bool console)
    {
        var exe = Path.Combine(root, UpdateInstall.Play);
        string local = FileVersionInfo.GetVersionInfo(exe).ProductVersion;
        var current = Parse(local);
        if (current == null) return false;
        try { if (!UpdateInstall.Idle(root)) return false; }
        catch (Exception) { return false; } // Inaccessible processes must not prevent ordinary startup.
        var release = Check(current);
        if (release == null || cancelled()) return false;
        string notes = (release.body ?? "").Trim();
        if (notes.Length > 600) notes = notes.Substring(0, 600) + "…";
        if (!confirm(String.Format("发现新版 {0}  →  {1}（{2:F1} MB）\r\n\r\n{3}\r\n\r\n将备份并替换插件及其配置，完成后自动启动。立即更新吗？",
            local, release.Tag, release.Zip.Size / 1048576.0, notes))) return false;

        string work = null;
        try
        {
            work = UpdateInstall.NewWorkspace(root);
            status("正在下载更新…");
            string archive = Path.Combine(work, "release.zip");
            int last = -1;
            using (var file = new FileStream(archive, FileMode.CreateNew, FileAccess.Write))
            {
                Fetch(release.Zip.Url, file, release.Zip.Size, bytes => {
                    if (cancelled()) throw new OperationCanceledException();
                    int percent = (int)(100 * bytes / release.Zip.Size);
                    if (percent != last) status("正在下载更新… " + percent + "%");
                    last = percent;
                });
                if (file.Length != release.Zip.Size) throw new InvalidDataException();
            }
            if (cancelled()) throw new OperationCanceledException();
            status("正在校验并安装更新…");
            UpdateInstall.StartWorker(work, exe, release.Tag, release.Zip.Digest.Substring(7), console);
            return true;
        }
        catch (Exception)
        {
            if (work != null) UpdateInstall.Cleanup(work);
            if (!cancelled()) status("下载未完成，继续使用当前版本…");
            return false;
        }
    }
}
