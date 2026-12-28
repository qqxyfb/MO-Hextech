using System;
using System.Diagnostics;
using System.Security.Principal;
using System.Threading;

// The client keeps the result alive for its lifetime, including later -Attach requests.
// PID alone is not a session identity. Never infer readiness from old log lines.
internal sealed class BridgeStatus : IDisposable
{
    private readonly EventWaitHandle ready, failed;

    internal BridgeStatus(Process client)
    {
        string name;
        using (WindowsIdentity user = WindowsIdentity.GetCurrent())
            name = @"Local\MO-Hextech." + user.User.Value + "." + client.Id + "." + client.StartTime.ToFileTimeUtc();
        ready = new EventWaitHandle(false, EventResetMode.ManualReset, name + ".Ready");
        failed = new EventWaitHandle(false, EventResetMode.ManualReset, name + ".Failed");
    }

    internal void Publish(bool success) { (success ? ready : failed).Set(); }

    internal int Wait(Process client, int timeoutMs)
    {
        var timer = Stopwatch.StartNew();
        var events = new WaitHandle[] { ready, failed };
        do
        {
            if (client.HasExited) return 5;
            int remaining = Math.Max(0, timeoutMs - (int)timer.ElapsedMilliseconds);
            int result = WaitHandle.WaitAny(events, Math.Min(remaining, 200));
            if (result == 0) return 0;
            if (result == 1) return 5;
        } while (timer.ElapsedMilliseconds < timeoutMs);
        return 13;
    }

    public void Dispose() { ready.Dispose(); failed.Dispose(); }
}
