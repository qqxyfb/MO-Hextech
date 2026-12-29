using System;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows.Forms;

internal sealed class LauncherWindow : Form
{
    private readonly string root = AppDomain.CurrentDomain.BaseDirectory;
    private readonly Label heading = new Label();
    private readonly TextBox message = new TextBox();
    private readonly ProgressBar progress = new ProgressBar();
    private readonly Button copy = new Button(), logs = new Button(), close = new Button();
    private readonly BackgroundWorker worker = new BackgroundWorker();
    private readonly Color accent = Color.FromArgb(119, 228, 248);
    private string detail = "";
    private int code = 14;
    private volatile bool stopping;

    [DllImport("shell32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
    private static extern bool SHObjectProperties(IntPtr owner, uint type, string path, string page);

    private const int ParentProcess = -1, StdOutput = -11, AccessDenied = 5;
    private const uint FileTypeDisk = 1, FileTypePipe = 3;

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool AttachConsole(int processId);

    [DllImport("kernel32.dll")]
    private static extern bool AllocConsole();

    [DllImport("kernel32.dll")]
    private static extern IntPtr GetStdHandle(int handle);

    [DllImport("kernel32.dll")]
    private static extern uint GetFileType(IntPtr handle);

    // Both front ends use the same startup checks, updater and helper.
    private static int Start(string[] args, Func<string, bool> confirm, Action<string> status,
        Func<bool> cancelled, bool console, out string detail)
    {
        string home = AppDomain.CurrentDomain.BaseDirectory;
        Guid id;
        bool restarted = Guid.TryParseExact(Environment.GetEnvironmentVariable(UpdateInstall.Restart), "N", out id);
        Environment.SetEnvironmentVariable(UpdateInstall.Restart, null);
        if (restarted) UpdateInstall.Cleanup(Path.Combine(home, "MO-Hextech", "update-" + id.ToString("N")));
        return Launch.Run(home, args, confirm, status, out detail, () => !restarted &&
            Environment.GetEnvironmentVariable("MO_HEXTECH_OFFLINE") != "1" &&
            ReleaseCheck.Offer(home, confirm, status, cancelled, console));
    }

    private static bool ConsoleConfirm(string text)
    {
        Console.WriteLine(text);
        Console.Write("[y/N] ");
        return String.Equals(Console.ReadLine(), "y", StringComparison.OrdinalIgnoreCase);
    }

    [STAThread]
    private static int Main(string[] args)
    {
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        if (args.Length == 1 && (args[0] == "--apply" || args[0] == "--apply-console"))
            return UpdateInstall.Apply(args[0] == "--apply-console");
        bool console = args.Length > 0 && args[0] == "--console";
        if (console)
        {
            // Attaching replaces redirected stdout on some Windows hosts.
            uint output = GetFileType(GetStdHandle(StdOutput));
            if (output != FileTypeDisk && output != FileTypePipe &&
                !AttachConsole(ParentProcess) && Marshal.GetLastWin32Error() != AccessDenied)
                AllocConsole();
            args = args.Skip(1).ToArray();
            Console.WriteLine("MO-Hextech");
        }
        bool first;
        using (var guard = new Mutex(false, Launch.MutexName(AppDomain.CurrentDomain.BaseDirectory), out first))
        {
            if (!first)
            {
                if (console) Console.WriteLine(Launch.Message(12));
                return 12;
            }
            string pending = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, UpdateInstall.Marker);
            if (File.Exists(pending))
            {
                string warning = "上次更新未完成。请保留备份并修复完整插件包。备份位置见：\r\n" + pending;
                if (console) Console.WriteLine(warning);
                else MessageBox.Show(warning, "MO-Hextech");
                return 11;
            }
            if (console)
            {
                string info;
                int result = Start(args, ConsoleConfirm, Console.WriteLine, () => false, true, out info);
                if (result != 0 && result != 14)
                    Console.WriteLine("{0}  {1}\r\n{2}", result, Launch.Message(result), info);
                return result;
            }
            using (var window = new LauncherWindow(args))
            {
                Application.Run(window);
                return window.code;
            }
        }
    }

    private LauncherWindow(string[] args)
    {
        Text = "MO-Hextech  ·  海克斯启动器";
        Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
        StartPosition = FormStartPosition.CenterScreen;
        FormBorderStyle = FormBorderStyle.FixedSingle;
        MaximizeBox = false;
        AutoScaleMode = AutoScaleMode.Dpi;
        AutoScaleDimensions = new SizeF(96, 96);
        BackColor = Color.FromArgb(21, 24, 41);
        ForeColor = Color.White;
        Font = new Font("Microsoft YaHei UI", 10);
        ClientSize = new Size(500, 164);

        var mark = new PictureBox { Image = Icon.ToBitmap(), SizeMode = PictureBoxSizeMode.Zoom };
        mark.SetBounds(26, 23, 36, 36);
        var name = new Label { Text = "MO-HEXTECH", ForeColor = accent, Font = new Font("Segoe UI", 12, FontStyle.Bold) };
        name.SetBounds(76, 29, 350, 30);
        heading.Font = new Font(Font, FontStyle.Bold);
        heading.Text = "正在检查游戏目录…";
        heading.SetBounds(26, 78, 450, 30);
        progress.Style = ProgressBarStyle.Marquee;
        progress.SetBounds(28, 126, 444, 6);
        message.ReadOnly = true;
        message.Multiline = true;
        message.ScrollBars = ScrollBars.Vertical;
        message.ForeColor = Color.Gainsboro;
        message.BackColor = BackColor;
        message.BorderStyle = BorderStyle.None;
        message.SetBounds(28, 116, 444, 138);
        message.Visible = false;
        Controls.AddRange(new Control[] { mark, name, heading, progress, message });
        AddButton(copy, "复制诊断", 28, delegate {
            try { Clipboard.SetText(heading.Text + "\r\n" + message.Text); copy.Text = "已复制"; }
            catch (Exception ex) { MessageBox.Show(this, ex.Message, Text); }
        });
        AddButton(logs, "打开日志目录", 155, delegate {
            if (code == 15)
            {
                const uint SHOP_FILEPATH = 2;
                if (!SHObjectProperties(Handle, SHOP_FILEPATH, Application.ExecutablePath, null))
                    MessageBox.Show(this, "请在游戏目录右键 MO-Hextech-Play.exe，选择“属性 → 兼容性”。", Text);
                return;
            }
            try { Process.Start(new ProcessStartInfo(Path.Combine(root, Launch.Bridge)) { UseShellExecute = true }); }
            catch (Exception ex) { MessageBox.Show(this, ex.Message, Text); }
        });
        AddButton(close, "关闭", 356, delegate { Close(); });
        close.BackColor = accent;
        close.ForeColor = BackColor;
        CancelButton = close;

        worker.WorkerReportsProgress = true;
        worker.ProgressChanged += delegate(object sender, ProgressChangedEventArgs e) {
            heading.Text = (string)e.UserState;
        };
        worker.DoWork += delegate(object sender, DoWorkEventArgs e) {
            Action<string> status = s => worker.ReportProgress(0, s);
            e.Result = Start(args, Confirm, status, () => stopping, false, out detail);
        };
        worker.RunWorkerCompleted += delegate(object sender, RunWorkerCompletedEventArgs e) {
            if (IsDisposed) return;
            code = e.Error == null ? (int)e.Result : 11;
            if (code == 0 || code == 14) { Close(); return; }
            progress.Visible = false;
            ClientSize = new Size(ClientSize.Width, close.Bottom + mark.Top);
            heading.Text = code == 15 ? "需要匹配客户端权限" : "启动未完成    ·    " + code;
            message.Text = Launch.Message(code) + "\r\n\r\n" + (e.Error == null ? detail : e.Error.Message) + "\r\n" + root;
            message.Visible = copy.Visible = close.Visible = true;
            logs.Visible = Directory.Exists(Path.Combine(root, Launch.Bridge));
            if (code == 15) logs.Text = "启动器属性";
            CenterToScreen();
            Activate();
            if (code == 15) logs.Focus();
            else close.Focus();
        };
        Shown += delegate { worker.RunWorkerAsync(); };
        FormClosing += delegate(object sender, FormClosingEventArgs e) {
            if (worker.IsBusy && e.CloseReason == CloseReason.UserClosing)
                e.Cancel = !(stopping = Confirm("停止等待吗？已经启动的客户端将继续运行。"));
        };
    }

    private bool Confirm(string text)
    {
        if (InvokeRequired) return (bool)Invoke(new Func<string, bool>(Confirm), text);
        return MessageBox.Show(this, text, Text, MessageBoxButtons.YesNo,
            MessageBoxIcon.Question, MessageBoxDefaultButton.Button2) == DialogResult.Yes;
    }

    private void AddButton(Button button, string text, int x, EventHandler action)
    {
        button.Text = text;
        button.SetBounds(x, 272, 116, 36);
        button.FlatStyle = FlatStyle.Flat;
        button.FlatAppearance.BorderColor = Color.FromArgb(84, 94, 127);
        button.Visible = false;
        button.Click += action;
        Controls.Add(button);
    }
}
