// MO-Hextech launcher parameter panel bridge (injected into clientdx.exe at runtime).
// Zero disk writes to official MO files: panel controls are created in memory, launcher
// settings are redirected in the in-memory ClientConfiguration INI object only.
using System;
using System.Collections;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Threading;
using System.Runtime.CompilerServices;
using System.Text.RegularExpressions;
using System.Linq.Expressions;
using HarmonyLib;

public static class HexBridgeBootstrap
{
    private static int _installed = 0;

    public static int Run(string bridgeDir)
    {
        if (Interlocked.CompareExchange(ref _installed, 1, 0) != 0) return 0;
        try
        {
            bool ready = HexBridge.Init(bridgeDir);
            HexBridge.Log(ready ? "Bridge initialization complete." : "Bridge hooks pending; background retry active.");
            return 0;
        }
        catch (Exception ex)
        {
            Interlocked.Exchange(ref _installed, 0);
            HexBridge.Log("Bootstrap failed: " + ex.GetType().Name + " " + ex.Message);
            return -1;
        }
    }
}

public static class HexBridge
{
    private sealed class SliderTriple
    {
        public string TrackName, LabelName, ProxyName, SpawnOption, DisplayText;
        public int Min, Max, DefaultValue;
    }

    private sealed class SliderBinding
    {
        public object Lobby, Track, Label, Proxy;
        public SliderTriple Spec;
        public bool Syncing;
    }

    private sealed class LobbyEntry
    {
        public object Lobby;
        public bool IsSkirmish;
        public object BuyDrop, TestCb;
        public long LastCustomBroadcastTicks;
    }

    private sealed class RefComparer : IEqualityComparer<object>
    {
        public new bool Equals(object x, object y) { return ReferenceEquals(x, y); }
        public int GetHashCode(object obj) { return RuntimeHelpers.GetHashCode(obj); }
    }

    private const string LobbyTypeNs = "DTAClient.DXGUI.Multiplayer.GameLobby.";
    private const string SkirmishTypeFull = LobbyTypeNs + "SkirmishLobby";
    private const string MultiplayerTypeFull = LobbyTypeNs + "MultiplayerGameLobby";
    private const string CustomMpPrefix = "HXOPT1 ";
    private const string IniHexExtraKey = "HexExtraTimeCards";
    private const string IniHexBuyKey = "HexBuyRounds";
    private const string IniHexRerollKey = "HexRerollCount";
    private const string IniHexTestKey = "HexTestMode";

    private static readonly SliderTriple[] Triples = new SliderTriple[]
    {
        new SliderTriple { TrackName = "trbHexExtraTime", LabelName = "lblHexExtraTimeValue",
                           ProxyName = "cmbHexExtraTimeProxy", SpawnOption = "HexExtraTimeCards",
                           DisplayText = "额外时间卡", Min = 0, Max = 9, DefaultValue = 0 },
        new SliderTriple { TrackName = "trbHexRerolls", LabelName = "lblHexRerollsValue",
                           ProxyName = "cmbHexRerollProxy", SpawnOption = "HexRerollCount",
                           DisplayText = "重选次数", Min = 0, Max = 10, DefaultValue = 2 },
    };

    private static readonly List<SliderBinding> Bindings = new List<SliderBinding>();
    private static readonly List<LobbyEntry> LobbyEntries = new List<LobbyEntry>();
    private static readonly HashSet<object> WiredProxies = new HashSet<object>(new RefComparer());
    private static readonly object SyncLock = new object();
    private static readonly object InitLock = new object();
    private static readonly object LogLock = new object();
    private static string _bridgeDir = "";
    private static Type _assetLoaderType = null;
    private static MethodInfo _createTextureMethod = null;
    private static object _thumbTexture = null;

    private static Assembly _harmonyAssembly = null;
    private static int _hooksInstalled = 0;
    private static int _launcherCfgApplied = 0;
    private static bool _applyingRemote = false;
    private static bool _loggedMissingLobbyTypes = false;
    private static bool _warnedLegacyRoot = false;
    private static int _retryCount = 0;
    private static Timer _retryTimer = null;
    private static Timer _heartbeatTimer = null;

    public static bool Init(string bridgeDir)
    {
        _bridgeDir = bridgeDir == null ? "" : bridgeDir;
        AppDomain.CurrentDomain.AssemblyResolve += OnAssemblyResolve;
        AppDomain.CurrentDomain.AssemblyLoad += OnAssemblyLoad;
        EnsureHarmonyLoaded();
        lock (SyncLock)
        {
            EnsureLauncherConfigInMemory();
            ApplyPatches();
        }

        lock (InitLock)
        {
            if (_retryTimer == null)
                _retryTimer = new Timer(RetryTimerCallback, null, 500, 500);
            if (_heartbeatTimer == null)
                _heartbeatTimer = new Timer(HeartbeatTimerCallback, null, 2000, 2000);
        }

        int waitedMs = 0;
        while (waitedMs < 15000 &&
               (Interlocked.CompareExchange(ref _hooksInstalled, 0, 0) == 0 ||
                Interlocked.CompareExchange(ref _launcherCfgApplied, 0, 0) == 0))
        {
            Thread.Sleep(100);
            waitedMs += 100;
        }
        return Interlocked.CompareExchange(ref _hooksInstalled, 0, 0) != 0 &&
               Interlocked.CompareExchange(ref _launcherCfgApplied, 0, 0) != 0;
    }

    private static void OnAssemblyLoad(object sender, AssemblyLoadEventArgs args)
    {
        try
        {
            string n = args.LoadedAssembly != null ? args.LoadedAssembly.GetName().Name : "";
            if (n == "ClientCore")
            {
                lock (SyncLock) EnsureLauncherConfigInMemory();
            }
            else if (n == "DTAClient" || n == "clientdx" || n == "clientogl" || n == "clientxna")
            {
                lock (SyncLock) ApplyPatches();
            }
        }
        catch (Exception ex)
        {
            Log("OnAssemblyLoad error: " + ex.GetType().Name + " " + ex.Message);
        }
    }

    private static void RetryTimerCallback(object state)
    {
        try
        {
            lock (SyncLock)
            {
                EnsureLauncherConfigInMemory();
                if (Interlocked.CompareExchange(ref _hooksInstalled, 0, 0) == 0) ApplyPatches();
            }
        }
        catch (Exception ex)
        {
            Log("RetryTimer error: " + ex.GetType().Name + " " + ex.Message);
        }
        bool done = Interlocked.CompareExchange(ref _hooksInstalled, 0, 0) != 0 &&
                    Interlocked.CompareExchange(ref _launcherCfgApplied, 0, 0) != 0;
        bool expired = ++_retryCount > 240; // stop retrying after ~2 minutes of failed attempts
        if (!done && !expired) return;
        if (!done && expired) Log("Stopped background hook retry after timeout.");
        Timer t = null;
        lock (InitLock)
        {
            t = _retryTimer;
            _retryTimer = null;
        }
        if (t != null) t.Dispose();
    }

    private static void HeartbeatTimerCallback(object state)
    {
        try
        {
            long nowTicks = DateTime.UtcNow.Ticks;
            lock (SyncLock)
            {
                foreach (LobbyEntry entry in LobbyEntries)
                {
                    if (entry == null || entry.IsSkirmish || entry.Lobby == null) continue;
                    if (!IsLobbyHost(entry.Lobby)) continue;
                    object enabledObj = GetProp(entry.Lobby, "Enabled");
                    if (enabledObj is bool && !(bool)enabledObj) continue;
                    if (nowTicks - entry.LastCustomBroadcastTicks < TimeSpan.FromSeconds(4).Ticks) continue;
                    BroadcastCustomParams(entry, nowTicks);
                }
            }
        }
        catch (Exception ex)
        {
            Log("HeartbeatTimer error: " + ex.Message);
        }
    }

    private static Assembly EnsureHarmonyLoaded()
    {
        if (_harmonyAssembly != null) return _harmonyAssembly;
        Assembly existing = FindAssembly("0Harmony");
        if (existing != null)
        {
            _harmonyAssembly = existing;
            return _harmonyAssembly;
        }
        string p = Path.Combine(_bridgeDir, "0Harmony.dll");
        _harmonyAssembly = Assembly.LoadFrom(p);
        return _harmonyAssembly;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void ApplyPatches()
    {
        if (Interlocked.CompareExchange(ref _hooksInstalled, 0, 0) != 0) return;

        Assembly clientAssembly = null;
        Type skirmishType = null, mpType = null;
        foreach (Assembly a in AppDomain.CurrentDomain.GetAssemblies())
        {
            Type st = null;
            try { st = a.GetType(SkirmishTypeFull, false); }
            catch { }
            if (st != null)
            {
                clientAssembly = a;
                skirmishType = st;
                mpType = a.GetType(MultiplayerTypeFull, false);
                break;
            }
        }
        if (clientAssembly == null || skirmishType == null || mpType == null)
        {
            if (!_loggedMissingLobbyTypes)
            {
                _loggedMissingLobbyTypes = true;
                Log("Lobby types not loaded yet; retry scheduled (assembly will be matched by lobby type, not file name).");
            }
            return;
        }

        Type lanType = clientAssembly.GetType(LobbyTypeNs + "LANGameLobby", false);
        Type cncType = clientAssembly.GetType(LobbyTypeNs + "CnCNetGameLobby", false);
        Type baseType = clientAssembly.GetType(LobbyTypeNs + "GameLobbyBase", false);

        var harmony = new Harmony("mo.hextech.launcher.panel");
        BindingFlags instFlags = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance;
        var postfix = new HarmonyMethod(typeof(HexBridge).GetMethod("OnLobbySwitchOn", BindingFlags.Public | BindingFlags.Static));
        var switchPatched = new HashSet<MethodInfo>();
        foreach (Type st in new[] { skirmishType, mpType, lanType, cncType })
        {
            if (st == null) continue;
            Type cur = st;
            MethodInfo impl = null;
            while (cur != null && impl == null)
            {
                impl = cur.GetMethod("SwitchOn", instFlags | BindingFlags.DeclaredOnly);
                cur = cur.BaseType;
            }
            if (impl != null && switchPatched.Add(impl)) harmony.Patch(impl, null, postfix, null, null);
        }

        var refreshPostfix = new HarmonyMethod(typeof(HexBridge).GetMethod("OnMpLobbyRefresh", BindingFlags.Public | BindingFlags.Static));
        var changeMapPostfix = new HarmonyMethod(typeof(HexBridge).GetMethod("OnLobbyChangeMap", BindingFlags.Public | BindingFlags.Static));
        var writeSpawnPostfix = new HarmonyMethod(typeof(HexBridge).GetMethod("OnWriteSpawnIniAdditions", BindingFlags.Public | BindingFlags.Static));
        var patched = new HashSet<MethodInfo>();
        foreach (Type t in new[] { mpType, lanType, cncType, baseType, skirmishType })
        {
            if (t == null) continue;
            foreach (MethodInfo m in t.GetMethods(instFlags | BindingFlags.DeclaredOnly))
            {
                if (!patched.Add(m)) continue;
                if (m.Name == "Refresh" && m.GetParameters().Length == 1)
                    harmony.Patch(m, null, refreshPostfix, null, null);
                else if (m.Name == "ChangeMap")
                    harmony.Patch(m, null, changeMapPostfix, null, null);
                else if (m.Name == "WriteSpawnIniAdditions" && m.GetParameters().Length == 1)
                    harmony.Patch(m, null, writeSpawnPostfix, null, null);
            }
        }

        // Skirmish persistence for bridge-owned controls (not in native DropDowns/CheckBoxes lists).
        MethodInfo saveSettings = skirmishType.GetMethod("SaveSettings", instFlags | BindingFlags.DeclaredOnly);
        if (saveSettings != null)
            harmony.Patch(saveSettings, null,
                new HarmonyMethod(typeof(HexBridge).GetMethod("OnSkirmishSaveSettings", BindingFlags.Public | BindingFlags.Static)), null, null);

        // Broadcast custom params after native game-option changes on host.
        MethodInfo optChanged = null;
        Type optCur = mpType;
        while (optCur != null && optChanged == null)
        {
            optChanged = optCur.GetMethod("OnGameOptionChanged", instFlags | BindingFlags.DeclaredOnly);
            optCur = optCur.BaseType;
        }
        if (optChanged != null)
            harmony.Patch(optChanged, null,
                new HarmonyMethod(typeof(HexBridge).GetMethod("OnMpGameOptionChanged", BindingFlags.Public | BindingFlags.Static)), null, null);

        // Custom MP transport that never alters native GO / OPTS list layouts or lengths.
        if (cncType != null)
        {
            MethodInfo ctcps = cncType.GetMethod("Channel_CTCPReceived", instFlags | BindingFlags.DeclaredOnly);
            if (ctcps != null)
                harmony.Patch(ctcps,
                    new HarmonyMethod(typeof(HexBridge).GetMethod("OnChannelCtcpReceived", BindingFlags.Public | BindingFlags.Static)),
                    null, null, null);
        }
        if (lanType != null)
        {
            MethodInfo lanMsg = lanType.GetMethod("HandleMessageFromServer", instFlags | BindingFlags.DeclaredOnly);
            if (lanMsg != null)
                harmony.Patch(lanMsg,
                    new HarmonyMethod(typeof(HexBridge).GetMethod("OnLanMessageFromServer", BindingFlags.Public | BindingFlags.Static)),
                    null, null, null);
        }

        _hooksInstalled = 1;
        _loggedMissingLobbyTypes = false;
        Log("Bridge installed on assembly " + clientAssembly.GetName().FullName + "; SwitchOn/Refresh/ChangeMap/WriteSpawnIni/MP sync hooks applied.");
    }

    private static Assembly OnAssemblyResolve(object sender, ResolveEventArgs args)
    {
        try
        {
            string simple = new AssemblyName(args.Name).Name;
            if (simple != "0Harmony") return null;
            return EnsureHarmonyLoaded();
        }
        catch { }
        return null;
    }

    // ---------- Harmony callbacks ----------

    public static void OnLobbySwitchOn(object __instance)
    {
        if (__instance == null) return;
        try
        {
            lock (SyncLock)
            {
                EnsureLauncherConfigInMemory();
                EnsureLobbyControls(__instance);
                SyncLobbyLocks(__instance);
                LobbyEntry entry = FindLobbyEntry(__instance);
                if (entry != null && !entry.IsSkirmish && IsLobbyHost(__instance))
                    BroadcastCustomParams(entry, DateTime.UtcNow.Ticks);
            }
        }
        catch (Exception ex)
        {
            Log("OnLobbySwitchOn error: " + ex.GetType().Name + " " + ex.Message);
        }
    }

    public static void OnMpLobbyRefresh(object __instance)
    {
        if (__instance == null) return;
        try
        {
            lock (SyncLock)
            {
                EnsureLobbyControls(__instance);
                SyncLobbyControlsState(__instance);
            }
        }
        catch (Exception ex)
        {
            Log("OnMpLobbyRefresh error: " + ex.Message);
        }
    }

    public static void OnLobbyChangeMap(object __instance)
    {
        if (__instance == null) return;
        try
        {
            lock (SyncLock)
            {
                if (FindLobbyEntry(__instance) == null) EnsureLobbyControls(__instance);
                SyncLobbyControlsState(__instance);
            }
        }
        catch (Exception ex)
        {
            Log("OnLobbyChangeMap error: " + ex.Message);
        }
    }

    public static void OnWriteSpawnIniAdditions(object __instance, object iniFile)
    {
        if (__instance == null || iniFile == null) return;
        try
        {
            lock (SyncLock)
            {
                if (FindLobbyEntry(__instance) == null) EnsureLobbyControls(__instance);
                EnsureLauncherConfigInMemory();
                int extra, buy, rerolls;
                bool test;
                ReadUiParams(__instance, out extra, out buy, out rerolls, out test);
                MethodInfo setStr = FindMethod(iniFile.GetType(), "SetStringValue", 3);
                if (setStr == null) return;
                setStr.Invoke(iniFile, new object[] { "Settings", IniHexExtraKey, extra.ToString(CultureInfo.InvariantCulture) });
                setStr.Invoke(iniFile, new object[] { "Settings", IniHexBuyKey, buy.ToString(CultureInfo.InvariantCulture) });
                setStr.Invoke(iniFile, new object[] { "Settings", IniHexRerollKey, rerolls.ToString(CultureInfo.InvariantCulture) });
                setStr.Invoke(iniFile, new object[] { "Settings", IniHexTestKey, test ? "1" : "0" });
            }
        }
        catch (Exception ex)
        {
            Log("OnWriteSpawnIniAdditions error: " + ex.GetType().Name + " " + ex.Message);
        }
    }

    public static void OnSkirmishSaveSettings(object __instance)
    {
        if (__instance == null) return;
        try
        {
            lock (SyncLock)
            {
                LobbyEntry entry = FindLobbyEntry(__instance);
                if (entry == null || !entry.IsSkirmish) return;
                string path = Path.Combine(GetGameRootPath(), "Client", "SkirmishSettings.ini");
                object sampleIni = GetProp(__instance, "GameOptionsIni");
                Type iniType = sampleIni != null ? sampleIni.GetType()
                    : FindTypeInLoadedAssembly("Rampastring.Tools", "Rampastring.Tools.IniFile");
                if (iniType == null || !File.Exists(path)) return;
                object ini = Activator.CreateInstance(iniType, new object[] { path });
                MethodInfo setStr = FindMethod(iniType, "SetStringValue", 3);
                MethodInfo writeIni = FindMethod(iniType, "WriteIniFile", 0);
                if (setStr == null || writeIni == null) return;

                int buy = Clamp(Convert.ToInt32(GetProp(entry.BuyDrop, "SelectedIndex")), 0, 4);
                bool test = Convert.ToBoolean(GetProp(entry.TestCb, "Checked"));
                setStr.Invoke(ini, new object[] { "GameOptions", GetProp(entry.BuyDrop, "Name") as string, buy.ToString(CultureInfo.InvariantCulture) });
                setStr.Invoke(ini, new object[] { "GameOptions", GetProp(entry.TestCb, "Name") as string, test.ToString() });
                foreach (SliderTriple spec in Triples)
                {
                    SliderBinding b = Bindings.FirstOrDefault(x => ReferenceEquals(x.Lobby, __instance) && x.Spec == spec);
                    if (b == null) continue;
                    int idx = Convert.ToInt32(GetProp(b.Proxy, "SelectedIndex"));
                    setStr.Invoke(ini, new object[] { "GameOptions", spec.ProxyName, Clamp(idx, 0, spec.Max - spec.Min).ToString(CultureInfo.InvariantCulture) });
                }
                writeIni.Invoke(ini, new object[0]);
            }
        }
        catch (Exception ex)
        {
            Log("OnSkirmishSaveSettings error: " + ex.GetType().Name + " " + ex.Message);
        }
    }

    public static void OnMpGameOptionChanged(object __instance)
    {
        if (__instance == null || _applyingRemote) return;
        try
        {
            lock (SyncLock)
            {
                if (!IsMpLobby(__instance) || !IsLobbyHost(__instance)) return;
                LobbyEntry entry = FindLobbyEntry(__instance);
                if (entry == null) return;
                BroadcastCustomParams(entry, DateTime.UtcNow.Ticks);
            }
        }
        catch (Exception ex)
        {
            Log("OnMpGameOptionChanged error: " + ex.Message);
        }
    }

    public static bool OnChannelCtcpReceived(object __instance, object e)
    {
        try
        {
            string message = e != null ? GetProp(e, "Message") as string : null;
            if (message == null || !message.StartsWith(CustomMpPrefix, StringComparison.Ordinal)) return true;
            lock (SyncLock)
            {
                string senderName = GetProp(e, "UserName") as string;
                object hostObj = GetFieldDeep(__instance.GetType(), __instance, "hostName");
                string hostName = hostObj as string;
                if (hostName != null && senderName != null && !string.Equals(senderName, hostName, StringComparison.OrdinalIgnoreCase))
                    return false;
                ApplyIncomingCustomParams(__instance, message.Substring(CustomMpPrefix.Length));
            }
            return false;
        }
        catch (Exception ex)
        {
            Log("OnChannelCtcpReceived error: " + ex.Message);
            return true;
        }
    }

    public static bool OnLanMessageFromServer(object __instance, string message)
    {
        try
        {
            if (message == null || !message.StartsWith(CustomMpPrefix, StringComparison.Ordinal)) return true;
            lock (SyncLock) ApplyIncomingCustomParams(__instance, message.Substring(CustomMpPrefix.Length));
            return false;
        }
        catch (Exception ex)
        {
            Log("OnLanMessageFromServer error: " + ex.Message);
            return true;
        }
    }

    // ---------- MP custom parameter sync ----------

    private static void ReadUiParams(object lobby, out int extra, out int buy, out int rerolls, out bool test)
    {
        extra = Triples[0].DefaultValue;
        buy = 1;
        rerolls = Triples[1].DefaultValue;
        test = false;
        foreach (SliderBinding b in Bindings)
        {
            if (!ReferenceEquals(b.Lobby, lobby) || b.Proxy == null) continue;
            int val = Convert.ToInt32(GetProp(b.Proxy, "SelectedIndex")) + b.Spec.Min;
            val = Clamp(val, b.Spec.Min, b.Spec.Max);
            if (b.Spec.SpawnOption == IniHexExtraKey) extra = val;
            else if (b.Spec.SpawnOption == IniHexRerollKey) rerolls = val;
        }
        LobbyEntry entry = FindLobbyEntry(lobby);
        if (entry != null)
        {
            if (entry.BuyDrop != null)
                buy = Clamp(Convert.ToInt32(GetProp(entry.BuyDrop, "SelectedIndex")), 0, 4);
            if (entry.TestCb != null)
                test = Convert.ToBoolean(GetProp(entry.TestCb, "Checked"));
        }
    }

    private static void BroadcastCustomParams(LobbyEntry entry, long nowTicks)
    {
        int extra, buy, rerolls;
        bool test;
        ReadUiParams(entry.Lobby, out extra, out buy, out rerolls, out test);
        string payload = extra.ToString(CultureInfo.InvariantCulture) + ";" +
                         buy.ToString(CultureInfo.InvariantCulture) + ";" +
                         rerolls.ToString(CultureInfo.InvariantCulture) + ";" +
                         (test ? "1" : "0");
        string msg = CustomMpPrefix + payload;
        entry.LastCustomBroadcastTicks = nowTicks;

        object channel = GetFieldDeep(entry.Lobby.GetType(), entry.Lobby, "channel");
        if (channel != null)
        {
            MethodInfo m = FindMethod(channel.GetType(), "SendCTCPMessage", 3);
            if (m != null)
            {
                ParameterInfo[] ps = m.GetParameters();
                object qm = ps[1].ParameterType.IsEnum ? Enum.ToObject(ps[1].ParameterType, 3) : Convert.ChangeType(3, ps[1].ParameterType, CultureInfo.InvariantCulture);
                m.Invoke(channel, new object[] { msg, qm, 11 });
                return;
            }
        }
        MethodInfo lanBroadcast = FindMethod(entry.Lobby.GetType(), "BroadcastMessage", 1);
        if (lanBroadcast != null) lanBroadcast.Invoke(entry.Lobby, new object[] { msg });
    }

    private static void ApplyIncomingCustomParams(object lobby, string payload)
    {
        if (!IsMpLobby(lobby) || IsLobbyHost(lobby)) return;
        if (payload == null) return;
        string[] parts = payload.Split(';');
        if (parts.Length < 4) return;
        int extra, buy, rerolls, testFlag;
        if (!int.TryParse(parts[0], NumberStyles.Integer, CultureInfo.InvariantCulture, out extra)) return;
        if (!int.TryParse(parts[1], NumberStyles.Integer, CultureInfo.InvariantCulture, out buy)) return;
        if (!int.TryParse(parts[2], NumberStyles.Integer, CultureInfo.InvariantCulture, out rerolls)) return;
        if (!int.TryParse(parts[3], NumberStyles.Integer, CultureInfo.InvariantCulture, out testFlag)) return;
        extra = Clamp(extra, 0, 9);
        buy = Clamp(buy, 0, 4);
        rerolls = Clamp(rerolls, 0, 10);
        bool test = testFlag != 0;
        ApplyUiParams(lobby, extra, buy, rerolls, test);
    }

    private static void ApplyUiParams(object lobby, int extra, int buy, int rerolls, bool test)
    {
        object oldSuppress = GetFieldDeep(lobby.GetType(), lobby, "disableGameOptionUpdateBroadcast");
        bool prevApplying = _applyingRemote;
        var savedSync = new List<KeyValuePair<SliderBinding, bool>>();
        try
        {
            _applyingRemote = true;
            SetFieldDeep(lobby.GetType(), lobby, "disableGameOptionUpdateBroadcast", true);
            foreach (SliderBinding b in Bindings)
            {
                if (!ReferenceEquals(b.Lobby, lobby)) continue;
                savedSync.Add(new KeyValuePair<SliderBinding, bool>(b, b.Syncing));
                b.Syncing = true;
                int val = b.Spec.SpawnOption == IniHexExtraKey ? extra : rerolls;
                int idx = Clamp(val, b.Spec.Min, b.Spec.Max) - b.Spec.Min;
                SetProp(b.Proxy, "SelectedIndex", idx);
                SetProp(b.Proxy, "UserSelectedIndex", idx);
                SetProp(b.Proxy, "HostSelectedIndex", idx);
            }
            LobbyEntry entry = FindLobbyEntry(lobby);
            if (entry != null)
            {
                if (entry.BuyDrop != null)
                {
                    SetProp(entry.BuyDrop, "SelectedIndex", buy);
                    SetProp(entry.BuyDrop, "UserSelectedIndex", buy);
                    SetProp(entry.BuyDrop, "HostSelectedIndex", buy);
                }
                if (entry.TestCb != null)
                {
                    SetProp(entry.TestCb, "Checked", test);
                    SetProp(entry.TestCb, "UserChecked", test);
                    SetProp(entry.TestCb, "HostChecked", test);
                }
            }
        }
        finally
        {
            foreach (var kv in savedSync) kv.Key.Syncing = kv.Value;
            if (oldSuppress != null) SetFieldDeep(lobby.GetType(), lobby, "disableGameOptionUpdateBroadcast", oldSuppress);
            else SetFieldDeep(lobby.GetType(), lobby, "disableGameOptionUpdateBroadcast", false);
            _applyingRemote = prevApplying;
        }
        SyncLobbyLocks(lobby);
        foreach (SliderBinding b in Bindings)
            if (ReferenceEquals(b.Lobby, lobby)) SyncFromProxy(b);
    }

    // ---------- Lobby UI construction ----------

    private static bool IsSkirmishLobby(object lobby)
    {
        return lobby != null && HasBaseType(lobby.GetType(), SkirmishTypeFull);
    }

    private static bool IsMpLobby(object lobby)
    {
        return lobby != null && HasBaseType(lobby.GetType(), MultiplayerTypeFull);
    }

    private static bool IsLobbyHost(object lobby)
    {
        if (lobby == null) return false;
        if (IsSkirmishLobby(lobby)) return true;
        FieldInfo f = FindFieldDeep(lobby.GetType(), "IsHost");
        if (f != null)
        {
            object v = f.GetValue(lobby);
            return v is bool && (bool)v;
        }
        object p = GetProp(lobby, "IsHost");
        return p is bool && (bool)p;
    }

    private static LobbyEntry FindLobbyEntry(object lobby)
    {
        foreach (LobbyEntry e in LobbyEntries)
            if (ReferenceEquals(e.Lobby, lobby)) return e;
        return null;
    }

    private static void EnsureLauncherConfigInMemory()
    {
        try
        {
            Type cfgType = FindTypeInLoadedAssembly("ClientCore", "ClientCore.ClientConfiguration");
            if (cfgType == null) return;
            PropertyInfo pi = cfgType.GetProperty("Instance", BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static);
            object inst = pi != null ? pi.GetValue(null, null) : null;
            object ini = GetFieldDeep(cfgType, inst, "clientDefinitionsIni");
            if (ini == null) return;

            MethodInfo getStr = FindMethod(ini.GetType(), "GetStringValue", 3);
            MethodInfo setStr = FindMethod(ini.GetType(), "SetStringValue", 3);
            if (getStr == null || setStr == null) return;

            string cur = Convert.ToString(getStr.Invoke(ini, new object[] { "Settings", "ExtraCommandLineParams", "" }));
            Match m = Regex.Match(cur ?? "", @"AFFINITY:(\d+)");
            string mask = m.Success ? m.Groups[1].Value : "255";
            string gameRoot = GetGameRootPath().TrimEnd('\\', '/');
            if (Directory.Exists(gameRoot)) Environment.CurrentDirectory = gameRoot;

            if (!_warnedLegacyRoot)
            {
                _warnedLegacyRoot = true;
                if (File.Exists(Path.Combine(gameRoot, "HEXCore.dll")) || File.Exists(Path.Combine(gameRoot, "MOExperience.dll")))
                    Log("WARNING: legacy root HEXCore.dll/MOExperience.dll found in game root. Remove old integrated package DLLs and restore ClientDefinitions.ini before using the zero-overwrite bundle, or vanilla Syringe will auto-load the root DLL.");
            }

            setStr.Invoke(ini, new object[] { "Settings", "GameLauncherExecutableName", "SyringeEx.exe" });
            setStr.Invoke(ini, new object[] { "Settings", "ExtraCommandLineParams",
                " -i=MO-Hextech\\Runtime\\HEXCore.dll -i=MO-Hextech\\Runtime\\MOExperience.dll --args=\"-SPAWN -CD -SPEEDCONTROL -LOG -AFFINITY:" + mask + "\" --nodetach" });
            if (Interlocked.CompareExchange(ref _launcherCfgApplied, 0, 0) == 0)
            {
                Interlocked.Exchange(ref _launcherCfgApplied, 1);
                Log("In-memory launcher config applied: GameLauncherExecutableName=SyringeEx.exe, ExtraCommandLineParams with Runtime -i= entries.");
            }
        }
        catch (Exception ex)
        {
            Log("EnsureLauncherConfigInMemory error: " + ex.Message);
        }
    }

    private static void EnsureLobbyControls(object lobby)
    {
        bool isSkirmish = IsSkirmishLobby(lobby);
        if (!isSkirmish && !IsMpLobby(lobby)) return;

        string pref = isSkirmish ? "" : "mp";
        Dictionary<string, object> children = FindChildrenByName(lobby);
        object wm = GetProp(lobby, "WindowManager");
        object gameOptionsIni = GetProp(lobby, "GameOptionsIni");
        if (wm == null) return;

        Assembly clientAsm = lobby.GetType().Assembly;
        Type ddType = clientAsm.GetType(LobbyTypeNs + "GameLobbyDropDown", false);
        Type cbType = clientAsm.GetType(LobbyTypeNs + "GameLobbyCheckBox", false);
        Assembly xnaAsm = FindAssembly("Rampastring.XNAUI");
        Type trackType = xnaAsm != null ? xnaAsm.GetType("Rampastring.XNAUI.XNAControls.XNATrackbar") : null;
        Type labelType = xnaAsm != null ? xnaAsm.GetType("Rampastring.XNAUI.XNAControls.XNALabel") : null;
        if (ddType == null || cbType == null || trackType == null || labelType == null)
        {
            Log("Control types unavailable for " + lobby.GetType().FullName);
            return;
        }

        object refLabel = children.ContainsKey("lblUnitCount") ? children["lblUnitCount"] : null;
        object refFont = refLabel != null ? GetProp(refLabel, "FontIndex") : null;

        // Panel layout in memory only. Matches SkirmishLobby.ini / MultiplayerGameLobby.ini geometry.
        SetClientRectByName(children, "PlayerOptionsPanel", null, null, 406, 340);
        SetClientRectByName(children, "GameOptionsPanel", null, null, 406, 340);
        SetClientRectByName(children, "MapPreviewBox", 378, 364, 800, 306);

        LobbyEntry entry = FindLobbyEntry(lobby);
        if (entry == null)
        {
            entry = new LobbyEntry { Lobby = lobby, IsSkirmish = isSkirmish };
            LobbyEntries.Add(entry);
        }

        // Controls are children of the lobby window for drawing/input, but intentionally NOT added to
        // native DropDowns / CheckBoxes lists so native GO/OPTS positional serialization and lengths
        // stay identical to vanilla clients. spawn.ini keys are written by OnWriteSpawnIniAdditions.

        string buyName = pref + "HexBuyRounds";
        string buyLabelName = isSkirmish ? "lblHexBuyRounds" : "lblMpHexBuyRounds";
        if (!children.ContainsKey(buyLabelName))
        {
            object lbl = NewLabel(labelType, wm, buyLabelName, "购买卡轮次", 994, 280, refFont);
            AddChild(lobby, lbl);
        }
        object buyDrop = children.ContainsKey(buyName) ? children[buyName] : null;
        if (buyDrop == null)
        {
            buyDrop = CreateDropDown(ddType, wm, gameOptionsIni, buyName, "0,1,2,3,4", 1,
                                     "HexBuyRounds", "购买卡轮次", 1068, 278, 100, 23, true);
            if (isSkirmish)
            {
                int savedBuy = ReadSkirmishOptionIndex(buyName, 1, 0, 4);
                SetProp(buyDrop, "UserSelectedIndex", savedBuy);
                SetProp(buyDrop, "HostSelectedIndex", savedBuy);
                SetProp(buyDrop, "SelectedIndex", savedBuy);
            }
            AddChild(lobby, buyDrop);
            HookNativeLobbyEvent(lobby, buyDrop, "Dropdown_SelectedIndexChanged", "SelectedIndexChanged");
            SetToolTip(buyDrop, "购买轮次：0=不可购买；1=原版一轮；2~4=买满普通-稀有-炫彩3张算一轮，剩余轮次重置后从普通重新购买");
        }
        entry.BuyDrop = buyDrop;

        string testName = pref + "HexTestMode";
        object cb = children.ContainsKey(testName) ? children[testName] : null;
        if (cb == null)
        {
            cb = CreateCheckBox(cbType, wm, gameOptionsIni, testName, 994, 312);
            if (isSkirmish)
            {
                bool savedTest = ReadSkirmishBoolOption(testName, false);
                SetProp(cb, "UserChecked", savedTest);
                SetProp(cb, "HostChecked", savedTest);
                SetProp(cb, "Checked", savedTest);
            }
            AddChild(lobby, cb);
            HookNativeLobbyEvent(lobby, cb, "ChkBox_CheckedChanged", "CheckedChanged");
            SetToolTip(cb, "开启后本局显示“测试 +30”按钮（每席位限1次，发30张卡并加60次重抽）；联机开启需房主同步、全员一致");
        }
        entry.TestCb = cb;

        for (int idx = 0; idx < Triples.Length; idx++)
        {
            SliderTriple spec = Triples[idx];
            string trackName = isSkirmish ? spec.TrackName : spec.TrackName.Replace("trbHex", "trbMpHex");
            string labelName = isSkirmish ? spec.LabelName : spec.LabelName.Replace("lblHex", "lblMpHex");
            string proxyName = isSkirmish ? spec.ProxyName : spec.ProxyName.Replace("cmbHex", "cmbMpHex");
            string textLabelName = isSkirmish ? ("lblHex" + (idx == 0 ? "ExtraTime" : "Rerolls"))
                                              : ("lblMpHex" + (idx == 0 ? "ExtraTime" : "Rerolls"));
            int yTrack = idx == 0 ? 278 : 312;
            int yText = idx == 0 ? 280 : 314;

            if (!children.ContainsKey(textLabelName))
            {
                object tl = NewLabel(labelType, wm, textLabelName, spec.DisplayText, 800, yText, refFont);
                AddChild(lobby, tl);
            }

            object valueLabel = children.ContainsKey(labelName) ? children[labelName] : null;
            if (valueLabel == null)
            {
                valueLabel = NewLabel(labelType, wm, labelName,
                                      spec.DefaultValue.ToString(CultureInfo.InvariantCulture), 964, yText, refFont);
                AddChild(lobby, valueLabel);
            }

            object track = children.ContainsKey(trackName) ? children[trackName] : null;
            if (track == null)
            {
                track = Activator.CreateInstance(trackType, new object[] { wm });
                SetProp(track, "Name", trackName);
                SetClientRect(track, 884, yTrack, 76, 22);
                SetProp(track, "MinValue", spec.Min);
                SetProp(track, "MaxValue", spec.Max);
                SetProp(track, "Value", spec.DefaultValue);
                SetProp(track, "BackgroundTexture", LoadTexture(gameOptionsIni, "trackbarbg.png"));
                AddChild(lobby, track);
                EnsureThumbTexture(track);
            }

            object proxy = children.ContainsKey(proxyName) ? children[proxyName] : null;
            if (proxy == null)
            {
                proxy = CreateDropDown(ddType, wm, gameOptionsIni, proxyName, BuildRangeList(spec.Min, spec.Max),
                                       spec.DefaultValue, spec.SpawnOption, spec.DisplayText,
                                       -300, -300, 80, 23, false);
                if (isSkirmish)
                {
                    int savedIdx = ReadSkirmishOptionIndex(proxyName, spec.DefaultValue - spec.Min, 0, spec.Max - spec.Min);
                    SetProp(proxy, "UserSelectedIndex", savedIdx);
                    SetProp(proxy, "HostSelectedIndex", savedIdx);
                    SetProp(proxy, "SelectedIndex", savedIdx);
                }
                AddChild(lobby, proxy);
                HookNativeLobbyEvent(lobby, proxy, "Dropdown_SelectedIndexChanged", "SelectedIndexChanged");
            }

            if (!WiredProxies.Contains(proxy))
            {
                WiredProxies.Add(proxy);
                var b = new SliderBinding { Lobby = lobby, Track = track, Label = valueLabel, Proxy = proxy, Spec = spec };
                HookSliderEvents(b);
                Bindings.Add(b);
                SyncFromProxy(b);
            }
            else
            {
                SliderBinding found = Bindings.FirstOrDefault(x => ReferenceEquals(x.Proxy, proxy));
                if (found != null) SyncFromProxy(found);
            }
        }
    }

    private static void SyncLobbyControlsState(object lobby)
    {
        // Keep bridge-owned controls aligned with native forced locks and host sync on map/refresh.
        SyncLobbyLocks(lobby);
        foreach (SliderBinding b in Bindings)
            if (ReferenceEquals(b.Lobby, lobby)) SyncFromProxy(b);
    }

    private static void SyncLobbyLocks(object lobby)
    {
        bool editable = IsSkirmishLobby(lobby) || IsLobbyHost(lobby);
        foreach (SliderBinding b in Bindings)
        {
            if (!ReferenceEquals(b.Lobby, lobby)) continue;
            SetProp(b.Proxy, "InputEnabled", editable);
            SetProp(b.Proxy, "AllowDropDown", editable);
        }
        LobbyEntry entry = FindLobbyEntry(lobby);
        if (entry != null)
        {
            if (entry.BuyDrop != null)
            {
                SetProp(entry.BuyDrop, "InputEnabled", editable);
                SetProp(entry.BuyDrop, "AllowDropDown", editable);
            }
            if (entry.TestCb != null)
            {
                SetProp(entry.TestCb, "AllowChanges", editable);
                SetProp(entry.TestCb, "InputEnabled", editable);
            }
        }
    }

    private static string BuildRangeList(int min, int max)
    {
        var parts = new List<string>();
        for (int i = min; i <= max; i++) parts.Add(i.ToString(CultureInfo.InvariantCulture));
        return string.Join(",", parts.ToArray());
    }

    private static object CreateDropDown(Type ddType, object wm, object ini, string name, string items,
                                        int defaultIndex, string spawnOption, string optionName,
                                        int x, int y, int w, int h, bool visible)
    {
        object dd = Activator.CreateInstance(ddType, new object[] { wm });
        SetProp(dd, "Name", name);
        ApplyIniAttr(dd, ini, "Items", items);
        ApplyIniAttr(dd, ini, "DefaultIndex", defaultIndex.ToString(CultureInfo.InvariantCulture));
        ApplyIniAttr(dd, ini, "DataWriteMode", "String");
        ApplyIniAttr(dd, ini, "SpawnIniOption", spawnOption);
        ApplyIniAttr(dd, ini, "OptionName", optionName);
        SetClientRect(dd, x, y, w, h);
        SetProp(dd, "Visible", visible);
        return dd;
    }

    private static object CreateCheckBox(Type cbType, object wm, object ini, string name, int x, int y)
    {
        object cb = Activator.CreateInstance(cbType, new object[] { wm });
        SetProp(cb, "Name", name);
        ApplyIniAttr(cb, ini, "Text", "测试模式");
        ApplyIniAttr(cb, ini, "SpawnIniOption", "HexTestMode");
        ApplyIniAttr(cb, ini, "EnabledSpawnIniValue", "1");
        ApplyIniAttr(cb, ini, "DisabledSpawnIniValue", "0");
        ApplyIniAttr(cb, ini, "Checked", "False");
        SetClientRect(cb, x, y, 120, 22);
        return cb;
    }

    private static void ApplyIniAttr(object ctrl, object ini, string key, string value)
    {
        MethodInfo m = FindMethod(ctrl.GetType(), "ParseAttributeFromINI", 3);
        if (m != null) m.Invoke(ctrl, new object[] { ini, key, value });
    }

    private static void SetToolTip(object ctrl, string text)
    {
        try
        {
            PropertyInfo p = FindProperty(ctrl.GetType(), "ToolTip");
            if (p != null && p.CanWrite) p.SetValue(ctrl, text, null);
            else ApplyIniAttr(ctrl, GetProp(ctrl, "GameOptionsIni"), "ToolTip", text);
        }
        catch { }
    }

    private static object LoadTexture(object ini, string fileName)
    {
        try
        {
            Type assetLoader = FindTypeInAssembly("Rampastring.XNAUI", "Rampastring.XNAUI.AssetLoader");
            if (assetLoader == null) return null;
            MethodInfo m = assetLoader.GetMethods().FirstOrDefault(x =>
                x.Name == "LoadTexture" && x.IsStatic && x.GetParameters().Length == 1);
            return m != null ? m.Invoke(null, new object[] { fileName }) : null;
        }
        catch { return null; }
    }

    private static object NewLabel(Type labelType, object wm, string name, string text, int x, int y, object fontIndex)
    {
        object lbl = Activator.CreateInstance(labelType, new object[] { wm });
        SetProp(lbl, "Name", name);
        SetClientRect(lbl, x, y, 10, 18);
        if (fontIndex != null) SetProp(lbl, "FontIndex", fontIndex);
        SetProp(lbl, "Text", text);
        return lbl;
    }

    private static void SetClientRectByName(Dictionary<string, object> children, string name, int? x, int? y, int w, int h)
    {
        if (!children.ContainsKey(name)) return;
        object c = children[name];
        int cx = x.HasValue ? x.Value : Convert.ToInt32(GetProp(c, "X"));
        int cy = y.HasValue ? y.Value : Convert.ToInt32(GetProp(c, "Y"));
        SetClientRect(c, cx, cy, w, h);
    }

    private static void SetClientRect(object ctrl, int x, int y, int w, int h)
    {
        PropertyInfo p = FindProperty(ctrl.GetType(), "ClientRectangle");
        if (p != null && p.CanWrite)
        {
            Type rt = p.PropertyType;
            object rect = Activator.CreateInstance(rt, new object[] { x, y, w, h });
            p.SetValue(ctrl, rect, null);
            return;
        }
        SetProp(ctrl, "X", x);
        SetProp(ctrl, "Y", y);
        SetProp(ctrl, "Width", w);
        SetProp(ctrl, "Height", h);
    }

    private static string GetGameRootPath()
    {
        try
        {
            Type pt = FindTypeInLoadedAssembly("ClientCore", "ClientCore.ProgramConstants");
            if (pt != null)
            {
                FieldInfo f = pt.GetField("GamePath", BindingFlags.Public | BindingFlags.Static | BindingFlags.NonPublic);
                string gp = f != null ? Convert.ToString(f.GetValue(null)) : null;
                if (!string.IsNullOrEmpty(gp)) return gp;
            }
        }
        catch { }
        string cwd = Environment.CurrentDirectory;
        if (!string.IsNullOrEmpty(cwd) && !cwd.EndsWith(Path.DirectorySeparatorChar.ToString()) && !cwd.EndsWith("/"))
            cwd += Path.DirectorySeparatorChar;
        return cwd;
    }

    private static string ReadSkirmishRawValue(string key)
    {
        try
        {
            string path = Path.Combine(GetGameRootPath(), "Client", "SkirmishSettings.ini");
            if (!File.Exists(path)) return null;
            string txt = File.ReadAllText(path);
            Match sec = Regex.Match(txt, @"(?ms)^\s*\[GameOptions\]\s*$(.*?)(?=^\s*\[|\z)");
            if (!sec.Success) return null;
            Match kv = Regex.Match(sec.Groups[1].Value, @"(?m)^\s*" + Regex.Escape(key) + @"\s*=\s*([^;\r\n]+)");
            if (!kv.Success) return null;
            return kv.Groups[1].Value.Trim();
        }
        catch { return null; }
    }

    private static int ReadSkirmishOptionIndex(string key, int defaultIndex, int min, int max)
    {
        string raw = ReadSkirmishRawValue(key);
        if (raw == null) return defaultIndex;
        int v;
        if (!int.TryParse(raw, NumberStyles.Integer, CultureInfo.InvariantCulture, out v)) return defaultIndex;
        return v >= min && v <= max ? v : defaultIndex;
    }

    private static bool ReadSkirmishBoolOption(string key, bool defaultValue)
    {
        string raw = ReadSkirmishRawValue(key);
        if (raw == null) return defaultValue;
        if (raw.Equals("True", StringComparison.OrdinalIgnoreCase) || raw == "1" || raw.Equals("yes", StringComparison.OrdinalIgnoreCase)) return true;
        if (raw.Equals("False", StringComparison.OrdinalIgnoreCase) || raw == "0" || raw.Equals("no", StringComparison.OrdinalIgnoreCase)) return false;
        return defaultValue;
    }

    private static void AddChild(object parent, object child)
    {
        MethodInfo addChild = FindMethod(parent.GetType(), "AddChild", 1);
        if (addChild != null) addChild.Invoke(parent, new object[] { child });
    }

    private static void HookNativeLobbyEvent(object lobby, object control, string methodName, string eventName)
    {
        MethodInfo mi = FindMethod(lobby.GetType(), methodName, 2);
        EventInfo ev = FindEvent(control.GetType(), eventName);
        if (mi == null || ev == null) return;
        try
        {
            Delegate d = CreateLobbyEventForwarder(ev.EventHandlerType, lobby, mi);
            ev.AddEventHandler(control, d);
        }
        catch (Exception ex)
        {
            Log("HookNativeLobbyEvent error: " + ex.Message);
        }
    }

    private static Delegate CreateLobbyEventForwarder(Type delegateType, object target, MethodInfo mi)
    {
        var invokeParams = delegateType.GetMethod("Invoke").GetParameters();
        var ps = invokeParams.Select(p => Expression.Parameter(p.ParameterType, p.Name)).ToArray();
        var args = new Expression[]
        {
            Expression.Constant(target),
            Expression.NewArrayInit(typeof(object),
                Expression.Convert(ps[0], typeof(object)),
                Expression.Convert(ps.Length > 1 ? (Expression)ps[1] : Expression.Constant(EventArgs.Empty), typeof(object)))
        };
        MethodInfo invokeMethod = typeof(MethodInfo).GetMethod("Invoke", new[] { typeof(object), typeof(object[]) });
        var call = Expression.Call(Expression.Constant(mi), invokeMethod, args);
        return Expression.Lambda(delegateType, call, ps).Compile();
    }

    private static Delegate CreateActionForwarder(Type delegateType, Action body)
    {
        var ps = delegateType.GetMethod("Invoke").GetParameters().Select(p => Expression.Parameter(p.ParameterType, p.Name)).ToArray();
        MethodInfo m = typeof(Action).GetMethod("Invoke");
        var call = Expression.Call(Expression.Constant(body), m, new Expression[0]);
        return Expression.Lambda(delegateType, call, ps).Compile();
    }

    private static bool IsDropDownLocked(object dd)
    {
        if (dd == null) return false;
        object allow = GetProp(dd, "AllowDropDown");
        if (allow is bool && !(bool)allow) return true;
        object input = GetProp(dd, "InputEnabled");
        if (input is bool && !(bool)input) return true;
        return false;
    }

    private static void HookSliderEvents(SliderBinding b)
    {
        object track = b.Track, label = b.Label, proxy = b.Proxy;
        SliderTriple spec = b.Spec;

        EventInfo trackEv = FindEvent(track.GetType(), "ValueChanged");
        if (trackEv != null)
        {
            EventHandler h = delegate(object s, EventArgs e)
            {
                if (b.Syncing) return;
                try
                {
                    if (IsDropDownLocked(proxy))
                    {
                        SyncFromProxy(b);
                        return;
                    }
                    b.Syncing = true;
                    int val = Clamp(Convert.ToInt32(GetProp(track, "Value")), spec.Min, spec.Max);
                    SetProp(proxy, "SelectedIndex", val - spec.Min);
                    SetProp(proxy, "UserSelectedIndex", val - spec.Min);
                    if (label != null) SetProp(label, "Text", val.ToString(CultureInfo.InvariantCulture));
                }
                catch { }
                finally { b.Syncing = false; }
            };
            trackEv.AddEventHandler(track, h);
        }

        EventInfo ddEv = FindEvent(proxy.GetType(), "SelectedIndexChanged");
        if (ddEv != null)
        {
            Action syncAction = delegate { SyncFromProxy(b); };
            Delegate d = CreateActionForwarder(ddEv.EventHandlerType, syncAction);
            ddEv.AddEventHandler(proxy, d);
        }
    }

    private static void SyncFromProxy(SliderBinding b)
    {
        if (b.Syncing || b.Track == null || b.Label == null || b.Proxy == null) return;
        try
        {
            b.Syncing = true;
            bool locked = IsDropDownLocked(b.Proxy);
            int idx = Convert.ToInt32(GetProp(b.Proxy, "SelectedIndex"));
            if (idx < 0) idx = b.Spec.DefaultValue - b.Spec.Min;
            int val = Clamp(idx + b.Spec.Min, b.Spec.Min, b.Spec.Max);
            SetProp(b.Track, "Value", val);
            SetProp(b.Label, "Text", val.ToString(CultureInfo.InvariantCulture));
            SetProp(b.Track, "InputEnabled", !locked);
        }
        catch { }
        finally { b.Syncing = false; }
    }

    private static void EnsureThumbTexture(object track)
    {
        // Real XNAUI signature is CreateTexture(Color color, int width, int height) (not int,int,Color).
        // trackbarButton.png is 100x45 and too wide for the 76px track, so generate a 10x22 thumb first.
        try
        {
            if (_thumbTexture == null)
            {
                if (_assetLoaderType == null)
                    _assetLoaderType = FindTypeInAssembly("Rampastring.XNAUI", "Rampastring.XNAUI.AssetLoader");
                if (_assetLoaderType != null && _createTextureMethod == null)
                {
                    _createTextureMethod = _assetLoaderType.GetMethods().FirstOrDefault(m =>
                    {
                        if (m.Name != "CreateTexture" || !m.IsStatic) return false;
                        ParameterInfo[] ps = m.GetParameters();
                        return ps.Length == 3 && ps[1].ParameterType == typeof(int) && ps[2].ParameterType == typeof(int) &&
                               ps[0].ParameterType.FullName == "Microsoft.Xna.Framework.Color";
                    });
                }
                if (_createTextureMethod != null)
                {
                    Type colorType = _createTextureMethod.GetParameters()[0].ParameterType;
                    object color = Activator.CreateInstance(colorType, new object[] { 235, 185, 70, 255 });
                    _thumbTexture = _createTextureMethod.Invoke(null, new[] { color, (object)10, (object)22 });
                }
            }
            if (_thumbTexture != null)
            {
                SetProp(track, "ButtonTexture", _thumbTexture);
                return;
            }
        }
        catch { }
        // Fallback only if runtime texture creation failed.
        object tex = LoadTexture(null, "trackbarButton.png");
        if (tex != null) SetProp(track, "ButtonTexture", tex);
    }

    private static int Clamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

    // ---------- Reflection helpers ----------

    private static Dictionary<string, object> FindChildrenByName(object parent)
    {
        var map = new Dictionary<string, object>(StringComparer.Ordinal);
        object children = GetProp(parent, "Children");
        if (children is IEnumerable)
        {
            foreach (object c in (IEnumerable)children)
            {
                string n = GetProp(c, "Name") as string;
                if (n != null && !map.ContainsKey(n)) map[n] = c;
            }
        }
        return map;
    }

    private static bool HasBaseType(Type t, string fullName)
    {
        Type cur = t;
        while (cur != null)
        {
            if (string.Equals(cur.FullName, fullName, StringComparison.Ordinal)) return true;
            cur = cur.BaseType;
        }
        return false;
    }

    private static PropertyInfo FindProperty(Type t, string name)
    {
        while (t != null)
        {
            PropertyInfo p = t.GetProperty(name, BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance | BindingFlags.Static | BindingFlags.DeclaredOnly);
            if (p != null) return p;
            t = t.BaseType;
        }
        return null;
    }

    private static object GetProp(object o, string name)
    {
        if (o == null) return null;
        PropertyInfo p = FindProperty(o.GetType(), name);
        return p != null && p.CanRead ? p.GetValue(o, null) : null;
    }

    private static void SetProp(object o, string name, object value)
    {
        if (o == null) return;
        PropertyInfo p = FindProperty(o.GetType(), name);
        if (p != null && p.CanWrite) p.SetValue(o, value, null);
    }

    private static FieldInfo FindFieldDeep(Type t, string name)
    {
        while (t != null)
        {
            FieldInfo f = t.GetField(name, BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance | BindingFlags.Static | BindingFlags.DeclaredOnly);
            if (f != null) return f;
            t = t.BaseType;
        }
        return null;
    }

    private static object GetFieldDeep(Type t, object o, string name)
    {
        if (t == null || o == null) return null;
        FieldInfo f = FindFieldDeep(t, name);
        return f != null ? f.GetValue(o) : null;
    }

    private static void SetFieldDeep(Type t, object o, string name, object value)
    {
        if (t == null || o == null) return;
        FieldInfo f = FindFieldDeep(t, name);
        if (f != null) f.SetValue(o, value);
    }

    private static MethodInfo FindMethod(Type t, string name, int paramCount)
    {
        while (t != null)
        {
            MethodInfo m = t.GetMethods(BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance | BindingFlags.Static | BindingFlags.DeclaredOnly)
                .FirstOrDefault(x => x.Name == name && x.GetParameters().Length == paramCount);
            if (m != null) return m;
            t = t.BaseType;
        }
        return null;
    }

    private static EventInfo FindEvent(Type t, string name)
    {
        while (t != null)
        {
            EventInfo e = t.GetEvent(name, BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance | BindingFlags.Static | BindingFlags.DeclaredOnly);
            if (e != null) return e;
            t = t.BaseType;
        }
        return null;
    }

    private static Assembly FindAssembly(string simpleName)
    {
        foreach (Assembly a in AppDomain.CurrentDomain.GetAssemblies())
            if (string.Equals(a.GetName().Name, simpleName, StringComparison.OrdinalIgnoreCase)) return a;
        return null;
    }

    private static Type FindTypeInAssembly(string asmName, string fullTypeName)
    {
        Assembly a = FindAssembly(asmName);
        return a != null ? a.GetType(fullTypeName) : null;
    }

    private static Type FindTypeInLoadedAssembly(string asmHint, string fullTypeName)
    {
        Assembly a = FindAssembly(asmHint);
        if (a != null)
        {
            Type t = a.GetType(fullTypeName);
            if (t != null) return t;
        }
        foreach (Assembly asm in AppDomain.CurrentDomain.GetAssemblies())
        {
            Type t = asm.GetType(fullTypeName);
            if (t != null) return t;
        }
        return null;
    }

    public static void Log(string message)
    {
        try
        {
            if (string.IsNullOrEmpty(_bridgeDir)) return;
            string path = Path.Combine(_bridgeDir, "bridge.log");
            string line = DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss.fff", CultureInfo.InvariantCulture) + " [panel] " + message + "\r\n";
            lock (LogLock) File.AppendAllText(path, line, System.Text.Encoding.UTF8);
        }
        catch { }
    }
}
