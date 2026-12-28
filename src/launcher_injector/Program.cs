// MO-Hextech zero-overwrite launcher/injector for clientdx.exe (compile as x64).
// Starts MentalOmegaClient.exe (or attaches to a running client with -Attach), finds
// clientdx.exe and injects MO-Hextech\Bridge\HEX.Bootstrap.x64.dll via LoadLibraryW.
// Never modifies clientdx.exe or any INI file on disk.
using System;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

internal static class Program
{
    private const uint PROCESS_CREATE_THREAD = 0x0002;
    private const uint PROCESS_QUERY_INFORMATION = 0x0400;
    private const uint PROCESS_VM_OPERATION = 0x0008;
    private const uint PROCESS_VM_WRITE = 0x0020;
    private const uint PROCESS_VM_READ = 0x0010;
    private const uint MEM_COMMIT = 0x1000;
    private const uint MEM_RESERVE = 0x2000;
    private const uint MEM_RELEASE = 0x8000;
    private const uint PAGE_READWRITE = 0x04;
    private const uint WAIT_OBJECT_0 = 0x00000000;

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern IntPtr OpenProcess(uint access, bool inheritHandle, int processId);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool CloseHandle(IntPtr handle);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern IntPtr VirtualAllocEx(IntPtr hProcess, IntPtr address, UIntPtr size, uint allocationType, uint protect);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool VirtualFreeEx(IntPtr hProcess, IntPtr address, UIntPtr size, uint freeType);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool WriteProcessMemory(IntPtr hProcess, IntPtr baseAddress, byte[] buffer, UIntPtr size, out UIntPtr written);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern IntPtr CreateRemoteThread(IntPtr hProcess, IntPtr threadAttributes, UIntPtr stackSize,
        IntPtr startAddress, IntPtr parameter, uint flags, out uint threadId);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern uint WaitForSingleObject(IntPtr handle, uint milliseconds);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool GetExitCodeThread(IntPtr hThread, out uint exitCode);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool IsWow64Process(IntPtr hProcess, out bool isWow64);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr GetModuleHandleW(string lpModuleName);

    [DllImport("kernel32.dll", CharSet = CharSet.Ansi, SetLastError = true)]
    private static extern IntPtr GetProcAddress(IntPtr hModule, string lpProcName);

    private static int Main(string[] args)
    {
        bool attach = false;
        foreach (string a in args) if (string.Equals(a, "-Attach", StringComparison.OrdinalIgnoreCase)) attach = true;

        string bridgeDir = Path.GetDirectoryName(new Uri(Assembly.GetExecutingAssembly().CodeBase).LocalPath);
        string gameRoot = Path.GetFullPath(Path.Combine(bridgeDir, "..", ".."));
        string bootstrapPath = Path.Combine(bridgeDir, "HEX.Bootstrap.x64.dll");
        if (!File.Exists(bootstrapPath))
        {
            Console.WriteLine("ERROR: Bootstrap DLL not found: " + bootstrapPath);
            return 2;
        }
        string shellExe = Path.Combine(gameRoot, "MentalOmegaClient.exe");
        if (!attach && !File.Exists(shellExe))
        {
            Console.WriteLine("ERROR: MentalOmegaClient.exe not found in game root: " + gameRoot);
            return 2;
        }

        int targetPid = 0;
        if (attach)
        {
            targetPid = FindClientDxPid(gameRoot);
            if (targetPid == 0)
            {
                Console.WriteLine("ERROR: No running clientdx.exe found for this game directory.");
                return 3;
            }
        }
        else
        {
            Console.WriteLine("Starting Mental Omega client: " + shellExe);
            Environment.CurrentDirectory = gameRoot;
            ProcessStartInfo psi = new ProcessStartInfo
            {
                FileName = shellExe,
                WorkingDirectory = gameRoot,
                UseShellExecute = false,
            };
            try
            {
                using (Process shell = Process.Start(psi)) { if (shell == null) return 6; }
            }
            catch (System.ComponentModel.Win32Exception ex)
            {
                if (ex.NativeErrorCode == 740)
                    Console.WriteLine("ERROR: Windows compatibility settings (AppCompat RUNASADMIN) require administrator rights to start MentalOmegaClient.exe. Right-click MO-Hextech-Play.exe and choose 'Run as administrator'.");
                else
                    Console.WriteLine("ERROR starting MentalOmegaClient.exe: " + ex.Message);
                return 6;
            }
            targetPid = WaitForClientDx(gameRoot, 30000);
            if (targetPid == 0)
            {
                Console.WriteLine("ERROR: Timed out waiting for clientdx.exe. Start the game normally, then run this tool with -Attach.");
                return 4;
            }
        }

        Console.WriteLine("Target clientdx.exe PID = " + targetPid);
        try
        {
            using (var client = Process.GetProcessById(targetPid))
            using (var status = new BridgeStatus(client))
            {
                InjectLibrary(targetPid, bootstrapPath);
                int rc = status.Wait(client, 30000);
                Console.WriteLine(rc == 0 ? "OK: Bridge ready." :
                    rc == 13 ? "Bridge readiness unconfirmed. Check bridge.log." :
                    "Bridge initialization failed or client exited.");
                return rc;
            }
        }
        catch (Exception ex)
        {
            Console.WriteLine("ERROR injecting bridge: " + ex.Message);
            return 5;
        }
    }

    private static int FindClientDxPid(string gameRoot)
    {
        string expected = Path.GetFullPath(Path.Combine(gameRoot, "Resources", "clientdx.exe"));
        foreach (Process p in Process.GetProcessesByName("clientdx"))
        {
            try
            {
                string path = p.MainModule.FileName;
                if (string.Equals(Path.GetFullPath(path), expected, StringComparison.OrdinalIgnoreCase)) return p.Id;
            }
            catch { }
            finally { p.Dispose(); }
        }
        return 0;
    }

    private static int WaitForClientDx(string gameRoot, int timeoutMs)
    {
        var timer = Stopwatch.StartNew();
        while (timer.ElapsedMilliseconds < timeoutMs)
        {
            int pid = FindClientDxPid(gameRoot);
            if (pid != 0) return pid;
            Thread.Sleep(100);
        }
        return 0;
    }

    private static void InjectLibrary(int pid, string dllPath)
    {
        uint rights = PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ;
        IntPtr hProcess = OpenProcess(rights, false, pid);
        if (hProcess == IntPtr.Zero) throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error(), "OpenProcess failed");
        IntPtr remoteMem = IntPtr.Zero;
        IntPtr hThread = IntPtr.Zero;
        try
        {
            bool wow64;
            if (!IsWow64Process(hProcess, out wow64)) throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error(), "IsWow64Process failed");
            if (wow64) throw new InvalidOperationException("Target clientdx.exe is 32-bit; zero-overwrite bootstrap expects the default 64-bit DirectX client.");

            byte[] pathBytes = Encoding.Unicode.GetBytes(dllPath + "\0");
            remoteMem = VirtualAllocEx(hProcess, IntPtr.Zero, new UIntPtr((uint)pathBytes.Length), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            if (remoteMem == IntPtr.Zero) throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error(), "VirtualAllocEx failed");

            UIntPtr written;
            if (!WriteProcessMemory(hProcess, remoteMem, pathBytes, new UIntPtr((uint)pathBytes.Length), out written))
                throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error(), "WriteProcessMemory failed");

            IntPtr kernel32 = GetModuleHandleW("kernel32.dll");
            IntPtr loadLibrary = GetProcAddress(kernel32, "LoadLibraryW");
            if (loadLibrary == IntPtr.Zero) throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error(), "GetProcAddress LoadLibraryW failed");

            uint tid;
            hThread = CreateRemoteThread(hProcess, IntPtr.Zero, UIntPtr.Zero, loadLibrary, remoteMem, 0, out tid);
            if (hThread == IntPtr.Zero) throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error(), "CreateRemoteThread failed");

            uint wait = WaitForSingleObject(hThread, 15000);
            if (wait != WAIT_OBJECT_0) throw new InvalidOperationException("Remote LoadLibrary thread did not complete within 15s (wait=" + wait + ").");
            uint exitCode = 0;
            GetExitCodeThread(hThread, out exitCode);
            if (exitCode == 0) throw new InvalidOperationException("Remote LoadLibraryW returned NULL (DLL failed to load in target process).");
        }
        finally
        {
            if (hThread != IntPtr.Zero) CloseHandle(hThread);
            if (remoteMem != IntPtr.Zero) VirtualFreeEx(hProcess, remoteMem, UIntPtr.Zero, MEM_RELEASE);
            CloseHandle(hProcess);
        }
    }
}
