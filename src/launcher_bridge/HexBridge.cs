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
#if HEX_NO_TEST_MODE
    public const bool TestModeEnabled = false;
#else
    public const bool TestModeEnabled = true;
#endif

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
            HexBridge.Fail();
            HexBridge.Log("Bootstrap failed: " + ex.GetType().Name + " " + ex.Message);
            return -1;
        }
    }
}

public static class HexBridge
{
    private sealed class ChoiceSpec
    {
        public string DropName, LabelName, LegacyProxyKey, SpawnOption, DisplayText, ItemsCsv, ToolTip;
        public int[] Values;
        public int DefaultIndex, DefaultValue;
    }

    private sealed class ChoiceBinding
    {
        public object Lobby, Drop;
        public ChoiceSpec Spec;
    }

    private sealed class LobbyParams
    {
        public int Extra = Choices[0].DefaultValue, Buy = 1, Rerolls = Choices[1].DefaultValue;
        public bool Test, AllowPause;
    }

    private sealed class LobbyEntry
    {
        public object Lobby;
        public bool IsSkirmish;
        public object BuyDrop, PauseCb;
        public object TestCb = null; // Absent in HEX_NO_TEST_MODE builds.
        public long LastCustomBroadcastTicks;
        public object RoomChannel;
        public string LastChannelMessage;
        public bool SyncNewMembers;
        public LobbyParams HostParams;
    }

    private const string LobbyTypeNs = "DTAClient.DXGUI.Multiplayer.GameLobby.";
    private const string SkirmishTypeFull = LobbyTypeNs + "SkirmishLobby";
    private const string MultiplayerTypeFull = LobbyTypeNs + "MultiplayerGameLobby";
    private const string CustomMpPrefix = "HXOPT1 ";
    private static readonly long CncSyncInterval = TimeSpan.FromSeconds(15).Ticks;
    private const string IniHexExtraKey = "HexExtraTimeCards";
    private const string IniHexBuyKey = "HexBuyRounds";
    private const string IniHexRerollKey = "HexRerollCount";
    private const string IniHexPauseKey = "HexAllowPause";
#if !HEX_NO_TEST_MODE
    private const string IniHexTestKey = "HexTestMode";
#endif

    private static readonly ChoiceSpec[] Choices = new ChoiceSpec[]
    {
        new ChoiceSpec { DropName = "HexExtraTimeCards", LabelName = "lblHexExtraTime",
                         LegacyProxyKey = "cmbHexExtraTimeProxy", SpawnOption = "HexExtraTimeCards",
                         DisplayText = "额外时间卡", ItemsCsv = "0,3,6,9",
                         Values = new int[] { 0, 3, 6, 9 }, DefaultIndex = 0, DefaultValue = 0,
                         ToolTip = "30:00后额外发放的时间卡张数：0 / 3 / 6 / 9（令牌基础品质按普通-稀有-炫彩循环，开牌按对应档位概率）" },
        new ChoiceSpec { DropName = "HexRerollCount", LabelName = "lblHexRerolls",
                         LegacyProxyKey = "cmbHexRerollProxy", SpawnOption = "HexRerollCount",
                         DisplayText = "重选次数", ItemsCsv = "0,2,4,6,8,10",
                         Values = new int[] { 0, 2, 4, 6, 8, 10 }, DefaultIndex = 1, DefaultValue = 2,
                         ToolTip = "开局初始重抽次数：0 / 2 / 4 / 6 / 8 / 10（重抽只刷未锁格；海克斯直觉+5与测试赠送照常叠加）" },
    };

    private static readonly List<ChoiceBinding> Bindings = new List<ChoiceBinding>();
    private static readonly List<LobbyEntry> LobbyEntries = new List<LobbyEntry>();
    private static readonly HashSet<MethodInfo> PatchedLauncherMethods = new HashSet<MethodInfo>();
    private static readonly HashSet<EventInfo> SubscribedLauncherEvents = new HashSet<EventInfo>();
    private static readonly object SyncLock = new object();
    private static readonly object InitLock = new object();
    private static readonly object LogLock = new object();
    private static string _bridgeDir = "";

    private static Assembly _harmonyAssembly = null;
    private static int _hooksInstalled = 0;
    private static int _launcherCfgApplied = 0;
    [ThreadStatic] private static bool _readingConfig;
    private static int _launcherGetterHooksInstalled = 0;
    private static int _inGameProcess = 0;
    private static bool _applyingRemote = false;
    private static bool _loggedMissingLobbyTypes = false;
    private static bool _warnedLegacyRoot = false;
    private static int _retryCount = 0;
    private static Timer _retryTimer = null;
    private static Timer _heartbeatTimer = null;

    private static BridgeStatus _status;
    private static bool _requiredLobbyMethods;

    private static bool Ready()
    {
        return Interlocked.CompareExchange(ref _hooksInstalled, 0, 0) != 0 &&
               _requiredLobbyMethods &&
               Interlocked.CompareExchange(ref _launcherCfgApplied, 0, 0) != 0 &&
               Interlocked.CompareExchange(ref _launcherGetterHooksInstalled, 0, 0) != 0;
    }

    internal static void Fail() { if (_status != null) _status.Publish(false); }

    public static bool Init(string bridgeDir)
    {
        using (var client = System.Diagnostics.Process.GetCurrentProcess())
            _status = new BridgeStatus(client);
        _bridgeDir = bridgeDir == null ? "" : bridgeDir;
        AppDomain.CurrentDomain.AssemblyResolve += OnAssemblyResolve;
        EnsureHarmonyLoaded();
        InitializePass();
        bool ready = Ready();

        lock (InitLock)
        {
            if (!ready && _retryTimer == null && (_hooksInstalled == 0 || _requiredLobbyMethods))
                _retryTimer = new Timer(RetryTimerCallback, null, 500, Timeout.Infinite);
            if (_heartbeatTimer == null)
                _heartbeatTimer = new Timer(HeartbeatTimerCallback, null, 2000, 2000);
        }

        if (ready) _status.Publish(true);
        return ready;
    }

    // AssemblyLoad is synchronous and Monitor is reentrant. Discover late dependencies
    // only after the previous pass has returned, never on the loader's stack.
    private static void InitializePass()
    {
        try
        {
            lock (SyncLock)
            {
                if (_retryCount == 0) Log("Initializing client configuration.");
                EnsureLauncherConfigInMemory();
                if (_retryCount == 0) Log("Initializing launcher properties.");
                EnsureLauncherGetterHooks();
                if (_retryCount == 0) Log("Initializing lobby.");
                ApplyPatches();
            }
        }
        catch (Exception ex)
        {
            Log("Initialization pass error: " + ex.GetType().Name + " " + ex.Message);
        }
    }

    private static void RetryTimerCallback(object state)
    {
        ++_retryCount;
        InitializePass();
        bool done = Ready();
        bool expired = _retryCount >= 240;
        if (!done && !expired && (_hooksInstalled == 0 || _requiredLobbyMethods))
        {
            _retryTimer.Change(500, Timeout.Infinite);
            return;
        }
        _status.Publish(done);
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
            if (Interlocked.CompareExchange(ref _inGameProcess, 0, 0) != 0)
            {
                bool gameAlive = false;
                try
                {
                    foreach (var p in System.Diagnostics.Process.GetProcessesByName("gamemd"))
                    {
                        try { gameAlive = p != null && !p.HasExited; } catch { }
                        finally { if (p != null) try { p.Dispose(); } catch { } }
                        if (gameAlive) break;
                    }
                }
                catch { gameAlive = true; }
                if (gameAlive) return;
                Interlocked.Exchange(ref _inGameProcess, 0);
            }
            lock (SyncLock)
            {
                foreach (LobbyEntry entry in LobbyEntries)
                {
                    if (entry == null || entry.IsSkirmish || entry.Lobby == null) continue;
                    if (!IsLobbyHost(entry.Lobby)) continue;
                    object enabledObj = GetProp(entry.Lobby, "Enabled");
                    if (enabledObj is bool && !(bool)enabledObj) continue;
                    BroadcastCustomParams(entry, nowTicks, heartbeat: true);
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
        bool required = lanType != null && cncType != null && baseType != null;
        bool writesSpawn = false;
        int receivers = 0, hostLaunches = 0;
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
            if (impl == null) required = false;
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
                {
                    harmony.Patch(m, null, writeSpawnPostfix, null, null);
                    writesSpawn = true;
                }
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
            // One snapshot for a batch of new members, never one immediate NOTICE per join.
            MethodInfo added = cncType.GetMethod("Channel_UserAdded", instFlags | BindingFlags.DeclaredOnly);
            if (added != null)
                harmony.Patch(added, null, new HarmonyMethod(typeof(HexBridge).GetMethod("OnCncUserAdded")));
            else Log("Channel_UserAdded unavailable; late joins will receive final launch parameters.");
            MethodInfo ctcps = cncType.GetMethod("Channel_CTCPReceived", instFlags | BindingFlags.DeclaredOnly);
            if (ctcps != null) receivers++;
            if (ctcps != null)
                harmony.Patch(ctcps,
                    new HarmonyMethod(typeof(HexBridge).GetMethod("OnChannelCtcpReceived", BindingFlags.Public | BindingFlags.Static)),
                    null, null, null);
        }
        if (lanType != null)
        {
            MethodInfo lanMsg = lanType.GetMethod("HandleMessageFromServer", instFlags | BindingFlags.DeclaredOnly);
            if (lanMsg != null) receivers++;
            if (lanMsg != null)
                harmony.Patch(lanMsg,
                    new HarmonyMethod(typeof(HexBridge).GetMethod("OnLanMessageFromServer", BindingFlags.Public | BindingFlags.Static)),
                    null, null, null);
        }

        // Flush final HXOPT1 before HostLaunchGame queues native START (type=2, priority=10).
        var hostLaunchPre = new HarmonyMethod(typeof(HexBridge).GetMethod("OnHostLaunchGamePrefix", BindingFlags.Public | BindingFlags.Static));
        var hostLaunchPatched = new HashSet<MethodInfo>();
        foreach (Type t in new[] { mpType, cncType, lanType })
        {
            if (t == null) continue;
            MethodInfo hl = t.GetMethod("HostLaunchGame", instFlags | BindingFlags.DeclaredOnly);
            // MultiplayerGameLobby.HostLaunchGame is abstract in the real client; patching it throws.
            if (hl == null || hl.IsAbstract || hl.GetMethodBody() == null || hl.GetParameters().Length != 0) continue;
            if (!hostLaunchPatched.Add(hl)) continue;
            try { harmony.Patch(hl, hostLaunchPre, null, null, null); hostLaunches++; }
            catch (Exception ex) { Log("HostLaunchGame patch skipped on " + t.FullName + ": " + ex.Message); }
        }

        HookRoomEvents(harmony, cncType, "OnJoined");
        HookRoomEvents(harmony, lanType, "PostJoin");
        _requiredLobbyMethods = required && writesSpawn && saveSettings != null && optChanged != null &&
                                receivers == 2 && hostLaunches >= 1;
        Interlocked.Exchange(ref _hooksInstalled, 1);
        if (!_requiredLobbyMethods)
        {
            Log("Required lobby methods missing. Check the DirectX client version.");
            Fail();
            return;
        }
        _loggedMissingLobbyTypes = false;
        Log("Bridge installed on assembly " + clientAssembly.GetName().FullName + "; SwitchOn/Refresh/ChangeMap/WriteSpawnIni/MP sync hooks applied.");
    }

    private static readonly ConditionalWeakTable<object, object> Announced = new ConditionalWeakTable<object, object>();
    private static string versionMessage;

    private static void HookRoomEvents(Harmony harmony, Type type, string joined)
    {
        if (type == null) return;
        try
        {
            // Lobby instances survive room changes, even in builds without version chat.
            const BindingFlags flags = BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly;
            MethodInfo clear = type.GetMethod("Clear", flags, null, Type.EmptyTypes, null);
            if (clear != null) harmony.Patch(clear, null, new HarmonyMethod(typeof(HexBridge).GetMethod("OnRoomClear")));
            MethodInfo setup = joined == "PostJoin" ? type.GetMethod("SetUp", flags) : null;
            if (setup != null) harmony.Patch(setup, new HarmonyMethod(typeof(HexBridge).GetMethod("OnRoomReset")),
                new HarmonyMethod(typeof(HexBridge).GetMethod("OnLanRoleChanged")));

            var info = typeof(HexBridge).Assembly.GetCustomAttribute<AssemblyInformationalVersionAttribute>();
            if (info == null || !Regex.IsMatch(info.InformationalVersion, @"\Av\d+\.\d+\.\d+(-beta\.\d+)?\z")) return;
            versionMessage = "[MO-Hextech] 当前版本：" + info.InformationalVersion;
            MethodInfo enter = type.GetMethod(joined, flags, null, Type.EmptyTypes, null);
            if (clear == null || enter == null || type.GetMethod("SendChatMessage", flags, null, new[] { typeof(string) }, null) == null) return;
            harmony.Patch(enter, null, new HarmonyMethod(typeof(HexBridge).GetMethod("OnRoomJoined")));
            // LANLobby.GameCreationWindow_NewGame calls SetUp but never PostJoin.
            if (setup != null && setup.GetParameters().Length > 0 && setup.GetParameters()[0].ParameterType == typeof(bool))
                harmony.Patch(setup, null, new HarmonyMethod(typeof(HexBridge).GetMethod("OnLanRoomSetup")));
        }
        catch (Exception ex) { Log("Room event hook unavailable: " + ex.Message); }
    }

    public static void OnLanRoomSetup(object __instance, bool __0)
    {
        if (__0) OnRoomJoined(__instance);
    }

    public static void OnRoomClear(object __instance)
    {
        lock (Announced) Announced.Remove(__instance);
        OnRoomReset(__instance);
    }

    public static void OnRoomReset(object __instance)
    {
        try
        {
            lock (SyncLock)
            {
                LobbyEntry entry = FindLobbyEntry(__instance);
                if (entry != null) ResetRoom(entry);
            }
        }
        catch (Exception ex) { Log("OnRoomReset error: " + ex.Message); }
    }

    public static void OnLanRoleChanged(object __instance)
    {
        try { lock (SyncLock) SyncLobbyLocks(__instance); }
        catch (Exception ex) { Log("OnLanRoleChanged error: " + ex.Message); }
    }

    public static void OnRoomJoined(object __instance)
    {
        try
        {
            lock (Announced)
            {
                object marker;
                if (Announced.TryGetValue(__instance, out marker)) return;
                Announced.Add(__instance, new object()); // Never retry an ambiguous send.
            }
            __instance.GetType().GetMethod("SendChatMessage", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic,
                null, new[] { typeof(string) }, null).Invoke(__instance, new object[] { versionMessage });
        }
        catch (Exception ex) { Log("Room version chat skipped: " + ex.GetType().Name); }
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
                LobbyEntry entry = FindLobbyEntry(__instance);
                if (entry == null) EnsureLobbyControls(__instance);
                else if (!entry.IsSkirmish) RestoreRoomParams(entry);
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
                LobbyEntry entry = FindLobbyEntry(__instance);
                bool multiplayer = IsMpLobby(__instance);
                if (multiplayer && entry != null) SyncRoom(entry);
                // A member never grants permission from local UI, even before the first snapshot.
                LobbyParams values;
                if (entry == null) values = new LobbyParams();
                else if (multiplayer && !IsLobbyHost(__instance)) values = entry.HostParams ?? new LobbyParams();
                else values = ReadUiParams(entry);
                MethodInfo setStr = FindMethod(iniFile.GetType(), "SetStringValue", 3);
                if (setStr == null) return;
                setStr.Invoke(iniFile, new object[] { "Settings", IniHexExtraKey, values.Extra.ToString(CultureInfo.InvariantCulture) });
                setStr.Invoke(iniFile, new object[] { "Settings", IniHexBuyKey, values.Buy.ToString(CultureInfo.InvariantCulture) });
                setStr.Invoke(iniFile, new object[] { "Settings", IniHexRerollKey, values.Rerolls.ToString(CultureInfo.InvariantCulture) });
#if !HEX_NO_TEST_MODE
                setStr.Invoke(iniFile, new object[] { "Settings", IniHexTestKey, values.Test ? "1" : "0" });
#endif
                if (multiplayer)
                    setStr.Invoke(iniFile, new object[] { "Settings", IniHexPauseKey, values.AllowPause ? "1" : "0" });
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
                setStr.Invoke(ini, new object[] { "GameOptions", GetProp(entry.BuyDrop, "Name") as string, buy.ToString(CultureInfo.InvariantCulture) });
#if !HEX_NO_TEST_MODE
                bool test = Convert.ToBoolean(GetProp(entry.TestCb, "Checked"));
                setStr.Invoke(ini, new object[] { "GameOptions", GetProp(entry.TestCb, "Name") as string, test.ToString() });
#endif
                foreach (ChoiceSpec spec in Choices)
                {
                    ChoiceBinding b = Bindings.FirstOrDefault(x => ReferenceEquals(x.Lobby, __instance) && x.Spec == spec);
                    if (b == null || b.Drop == null) continue;
                    int idx = Clamp(Convert.ToInt32(GetProp(b.Drop, "SelectedIndex")), 0, spec.Values.Length - 1);
                    int val = spec.Values[idx];
                    setStr.Invoke(ini, new object[] { "GameOptions", spec.SpawnOption, val.ToString(CultureInfo.InvariantCulture) });
                }
                writeIni.Invoke(ini, new object[0]);
            }
        }
        catch (Exception ex)
        {
            Log("OnSkirmishSaveSettings error: " + ex.GetType().Name + " " + ex.Message);
        }
    }

    public static void OnCncUserAdded(object __instance)
    {
        lock (SyncLock)
        {
            LobbyEntry entry = FindLobbyEntry(__instance);
            if (entry != null && IsLobbyHost(__instance)) entry.SyncNewMembers = true;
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

    public static bool OnChannelCtcpReceived(object __instance, object __0, object e)
    {
        try
        {
            string message = e != null ? GetProp(e, "Message") as string : null;
            if (message == null || !message.StartsWith(CustomMpPrefix, StringComparison.Ordinal)) return true;
            lock (SyncLock)
            {
                string senderName = GetProp(e, "UserName") as string;
                string hostName = GetFieldDeep(__instance.GetType(), __instance, "hostName") as string;
                if (string.IsNullOrWhiteSpace(hostName) || !string.Equals(senderName, hostName, StringComparison.OrdinalIgnoreCase))
                    return false;
                object channel = GetFieldDeep(__instance.GetType(), __instance, "channel");
                if (channel == null || (channel.GetType().IsInstanceOfType(__0) && !ReferenceEquals(__0, channel))) return false;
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

    public static void OnHostLaunchGamePrefix(object __instance)
    {
        if (__instance == null || _applyingRemote) return;
        try
        {
            lock (SyncLock)
            {
                if (!IsMpLobby(__instance) || !IsLobbyHost(__instance)) return;
                if (FindLobbyEntry(__instance) == null) EnsureLobbyControls(__instance);
                LobbyEntry entry = FindLobbyEntry(__instance);
                if (entry != null) BroadcastCustomParams(entry, DateTime.UtcNow.Ticks, final: true);
            }
        }
        catch (Exception ex)
        {
            Log("OnHostLaunchGamePrefix error: " + ex.GetType().Name + " " + ex.Message);
        }
    }

    // ---------- MP custom parameter sync ----------

    private static void ResetRoom(LobbyEntry entry)
    {
        entry.RoomChannel = null;
        entry.LastCustomBroadcastTicks = 0;
        entry.LastChannelMessage = null;
        entry.SyncNewMembers = false;
        entry.HostParams = null;
        ApplyUiParams(entry, new LobbyParams());
    }

    private static void SyncRoom(LobbyEntry entry)
    {
        object channel = GetFieldDeep(entry.Lobby.GetType(), entry.Lobby, "channel");
        if (entry.RoomChannel != null && !ReferenceEquals(entry.RoomChannel, channel)) ResetRoom(entry);
        entry.RoomChannel = channel;
    }

    private static void RestoreRoomParams(LobbyEntry entry)
    {
        SyncRoom(entry);
        if (!IsLobbyHost(entry.Lobby)) ApplyUiParams(entry, entry.HostParams ?? new LobbyParams());
    }

    private static LobbyParams ReadUiParams(LobbyEntry entry)
    {
        var values = new LobbyParams();
        foreach (ChoiceBinding b in Bindings)
        {
            if (!ReferenceEquals(b.Lobby, entry.Lobby) || b.Drop == null) continue;
            int idx = Clamp(Convert.ToInt32(GetProp(b.Drop, "SelectedIndex")), 0, b.Spec.Values.Length - 1);
            int val = b.Spec.Values[idx];
            if (b.Spec.SpawnOption == IniHexExtraKey) values.Extra = val;
            else if (b.Spec.SpawnOption == IniHexRerollKey) values.Rerolls = val;
        }
        if (entry.BuyDrop != null)
            values.Buy = Clamp(Convert.ToInt32(GetProp(entry.BuyDrop, "SelectedIndex")), 0, 4);
        values.Test = Convert.ToBoolean(GetProp(entry.TestCb, "Checked"));
        values.AllowPause = Convert.ToBoolean(GetProp(entry.PauseCb, "Checked"));
        return values;
    }

    private static void BroadcastCustomParams(LobbyEntry entry, long nowTicks, bool heartbeat = false, bool final = false)
    {
        SyncRoom(entry);
        object channel = entry.RoomChannel;
        long elapsed = nowTicks - entry.LastCustomBroadcastTicks;
        if (channel != null)
        {
            // The timer re-reads the current controls, so a burst never loses its last change.
            if (!final && elapsed >= 0 && elapsed < CncSyncInterval) return;
        }
        else if (heartbeat && elapsed < TimeSpan.FromSeconds(4).Ticks) return;

        LobbyParams values = ReadUiParams(entry);
        // Preserve the original four-field wire format unless pause is explicitly enabled.
        string msg = CustomMpPrefix + values.Extra.ToString(CultureInfo.InvariantCulture) + ";" +
                     values.Buy.ToString(CultureInfo.InvariantCulture) + ";" +
                     values.Rerolls.ToString(CultureInfo.InvariantCulture) + ";" +
                     (values.Test ? "1" : "0") + (values.AllowPause ? ";1" : "");
        if (channel != null)
        {
            if (!final && !entry.SyncNewMembers && entry.LastChannelMessage == msg) return;
            MethodInfo m = FindMethod(channel.GetType(), "SendCTCPMessage", 3);
            if (m != null)
            {
                ParameterInfo[] ps = m.GetParameters();
                // QueuedMessageType.INSTANT_MESSAGE = 13 calls Connection.SendMessage directly under lock.
                // type=3 (GAME_SETTINGS_MESSAGE) replaces the first queued type-3 message (which can be GO),
                // and priority-11 queue items can jump ahead of START (type=2, priority=10) on the ~2.5s send timer.
                object qm = ps[1].ParameterType.IsEnum ? Enum.ToObject(ps[1].ParameterType, 13) : Convert.ChangeType(13, ps[1].ParameterType, CultureInfo.InvariantCulture);
                entry.LastCustomBroadcastTicks = nowTicks;
                m.Invoke(channel, new object[] { msg, qm, 11 });
                entry.LastChannelMessage = msg;
                entry.SyncNewMembers = false;
                return;
            }
        }
        MethodInfo lanBroadcast = FindMethod(entry.Lobby.GetType(), "BroadcastMessage", 1);
        if (lanBroadcast != null)
        {
            entry.LastCustomBroadcastTicks = nowTicks;
            lanBroadcast.Invoke(entry.Lobby, new object[] { msg });
        }
    }

    private static void ApplyIncomingCustomParams(object lobby, string payload)
    {
        if (!IsMpLobby(lobby) || IsLobbyHost(lobby)) return;
        if (payload == null) return;
        string[] parts = payload.Split(';');
        if (parts.Length != 4 && parts.Length != 5) return;
        if (parts.Length == 5 && parts[4] != "0" && parts[4] != "1") return;
        int extra, buy, rerolls, testFlag;
        if (!int.TryParse(parts[0], NumberStyles.Integer, CultureInfo.InvariantCulture, out extra)) return;
        if (!int.TryParse(parts[1], NumberStyles.Integer, CultureInfo.InvariantCulture, out buy)) return;
        if (!int.TryParse(parts[2], NumberStyles.Integer, CultureInfo.InvariantCulture, out rerolls)) return;
        if (!int.TryParse(parts[3], NumberStyles.Integer, CultureInfo.InvariantCulture, out testFlag)) return;
        LobbyEntry entry = FindLobbyEntry(lobby);
        if (entry == null)
        {
            entry = new LobbyEntry { Lobby = lobby, IsSkirmish = false };
            LobbyEntries.Add(entry);
        }
        SyncRoom(entry);
        entry.HostParams = new LobbyParams {
            Extra = Clamp(extra, 0, 9), Buy = Clamp(buy, 0, 4), Rerolls = Clamp(rerolls, 0, 10),
            Test = testFlag != 0, AllowPause = parts.Length == 5 && parts[4] == "1"
        };
        ApplyUiParams(entry, entry.HostParams);
    }

    private static void ApplyUiParams(LobbyEntry entry, LobbyParams values)
    {
        object lobby = entry.Lobby;
        object oldSuppress = GetFieldDeep(lobby.GetType(), lobby, "disableGameOptionUpdateBroadcast");
        bool prevApplying = _applyingRemote;
        try
        {
            _applyingRemote = true;
            SetFieldDeep(lobby.GetType(), lobby, "disableGameOptionUpdateBroadcast", true);
            foreach (ChoiceBinding b in Bindings)
            {
                if (!ReferenceEquals(b.Lobby, lobby) || b.Drop == null) continue;
                int val = b.Spec.SpawnOption == IniHexExtraKey ? values.Extra : values.Rerolls;
                int idx = NearestOptionIndex(b.Spec, val);
                SetProp(b.Drop, "SelectedIndex", idx);
                SetProp(b.Drop, "UserSelectedIndex", idx);
                SetProp(b.Drop, "HostSelectedIndex", idx);
            }
            SetProp(entry.BuyDrop, "SelectedIndex", values.Buy);
            SetProp(entry.BuyDrop, "UserSelectedIndex", values.Buy);
            SetProp(entry.BuyDrop, "HostSelectedIndex", values.Buy);
            SetCheckBox(entry.TestCb, values.Test);
            SetCheckBox(entry.PauseCb, values.AllowPause);
        }
        finally
        {
            if (oldSuppress != null) SetFieldDeep(lobby.GetType(), lobby, "disableGameOptionUpdateBroadcast", oldSuppress);
            else SetFieldDeep(lobby.GetType(), lobby, "disableGameOptionUpdateBroadcast", false);
            _applyingRemote = prevApplying;
        }
        SyncLobbyLocks(lobby);
    }

    private static void SetCheckBox(object cb, bool value)
    {
        SetProp(cb, "Checked", value);
        SetProp(cb, "UserChecked", value);
        SetProp(cb, "HostChecked", value);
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

    private static List<Type> GetLoadedTypes(string fullTypeName)
    {
        List<Type> found = new List<Type>();
        foreach (Assembly asm in AppDomain.CurrentDomain.GetAssemblies())
        {
            Type t = null;
            try { t = asm.GetType(fullTypeName, false); } catch { }
            if (t != null && !found.Contains(t)) found.Add(t);
        }
        return found;
    }

    private static void EnsureLauncherConfigInMemory()
    {
        if (_readingConfig) return;
        _readingConfig = true;
        try
        {
            List<Type> cfgTypes = GetLoadedTypes("ClientCore.ClientConfiguration");
            if (cfgTypes.Count == 0) return;

            string gameRoot = GetGameRootPath().TrimEnd('\\', '/');
            if (gameRoot.Length > 0 && Directory.Exists(gameRoot)) Environment.CurrentDirectory = gameRoot;

            if (!_warnedLegacyRoot)
            {
                _warnedLegacyRoot = true;
                if (gameRoot.Length > 0 && (File.Exists(Path.Combine(gameRoot, "HEXCore.dll")) || File.Exists(Path.Combine(gameRoot, "MOExperience.dll"))))
                    Log("WARNING: legacy root HEXCore.dll/MOExperience.dll found in game root. Remove old integrated package DLLs and restore ClientDefinitions.ini before using the zero-overwrite bundle, or vanilla Syringe will auto-load the root DLL.");
            }

            int applied = 0;
            BindingFlags sflags = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static;
            foreach (Type cfgType in cfgTypes)
            {
                PropertyInfo pi = cfgType.GetProperty("Instance", sflags);
                object inst = pi != null ? pi.GetValue(null, null) : null;
                object ini = GetFieldDeep(cfgType, inst, "clientDefinitionsIni");
                if (ini == null) continue;

                MethodInfo getStr = FindMethod(ini.GetType(), "GetStringValue", 3);
                MethodInfo setStr = FindMethod(ini.GetType(), "SetStringValue", 3);
                if (getStr == null || setStr == null) continue;

                string cur = Convert.ToString(getStr.Invoke(ini, new object[] { "Settings", "ExtraCommandLineParams", "" }));
                Match m = Regex.Match(cur ?? "", @"AFFINITY:(\d+)");
                string mask = m.Success ? m.Groups[1].Value : "255";
                setStr.Invoke(ini, new object[] { "Settings", "GameLauncherExecutableName", "SyringeEx.exe" });
                setStr.Invoke(ini, new object[] { "Settings", "ExtraCommandLineParams", LauncherExtraParams(mask) });
                applied++;
            }
            if (applied > 0 && Interlocked.CompareExchange(ref _launcherCfgApplied, 0, 0) == 0)
            {
                Interlocked.Exchange(ref _launcherCfgApplied, 1);
                Log("In-memory launcher config applied: GameLauncherExecutableName=SyringeEx.exe, ExtraCommandLineParams with Ares/cncnet + .syx -i= entries (instances=" + applied + ").");
            }
        }
        catch (Exception ex)
        {
            Log("EnsureLauncherConfigInMemory error: " + ex.Message);
        }
        finally { _readingConfig = false; }
    }

    private static string LauncherExtraParams(string mask)
    {
        // SyringeEx with -i= skips the default *.dll scan, so official hook modules (Ares/cncnet) must be listed too.
        // FindDLLs opens/loads cFileName relative to CWD, so .syx plugin files live in game root (ignored by vanilla *.dll scan).
        string autoLoad = File.Exists(Path.Combine(GetGameRootPath(), "AutoLoad_nolog.dll"))
            ? " -i=AutoLoad_nolog.dll" : "";
        return " -i=Ares.dll -i=cncnet5.dll -i=cncnet5mo.dll" + autoLoad
            + " -i=MOExperience.syx -i=HEXCore.syx --args=\"-SPAWN -CD -SPEEDCONTROL -LOG -AFFINITY:" + mask + "\" --nodetach";
    }

    // StartGameProcess reads ExtraExeCommandLineParameters into a local before GameProcessStarting, and
    // RefreshSettings() rebuilds clientDefinitionsIni from disk. Cover all ClientConfiguration copies via
    // property Postfixes AND hook StartGameProcess entry to write the live INI object right before it reads.
    private static void EnsureLauncherGetterHooks()
    {
        if (_launcherGetterHooksInstalled != 0) return;
        try
        {
            List<Type> cfgTypes = GetLoadedTypes("ClientCore.ClientConfiguration");
            List<Type> procTypes = GetLoadedTypes("ClientGUI.GameProcessLogic");
            if (cfgTypes.Count == 0) return;
            BindingFlags flags = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance;

            var harmony = new Harmony("mo.hextech.launcher.panel");
            var extraPost = new HarmonyMethod(typeof(HexBridge).GetMethod("OnGetExtraExeCommandLineParameters", BindingFlags.Public | BindingFlags.Static));
            var launcherPost = new HarmonyMethod(typeof(HexBridge).GetMethod("OnGetGameLauncherExecutableName", BindingFlags.Public | BindingFlags.Static));
            var refreshPost = new HarmonyMethod(typeof(HexBridge).GetMethod("OnRefreshSettings", BindingFlags.Public | BindingFlags.Static));
            int added = 0;
            bool gettersFound = true;

            foreach (Type cfgType in cfgTypes)
            {
                MethodInfo extraGet = cfgType.GetMethod("get_ExtraExeCommandLineParameters", flags);
                MethodInfo launcherGet = cfgType.GetMethod("get_GameLauncherExecutableName", flags);
                MethodInfo refresh = cfgType.GetMethod("RefreshSettings", flags);
                if (extraGet == null || launcherGet == null) gettersFound = false;
                if (extraGet != null && !PatchedLauncherMethods.Contains(extraGet)) { harmony.Patch(extraGet, null, extraPost, null, null); PatchedLauncherMethods.Add(extraGet); added++; }
                if (launcherGet != null && !PatchedLauncherMethods.Contains(launcherGet)) { harmony.Patch(launcherGet, null, launcherPost, null, null); PatchedLauncherMethods.Add(launcherGet); added++; }
                if (refresh != null && refresh.GetParameters().Length == 0 && !PatchedLauncherMethods.Contains(refresh)) { harmony.Patch(refresh, null, refreshPost, null, null); PatchedLauncherMethods.Add(refresh); added++; }
            }

            int procHooked = 0;
            var startPre = new HarmonyMethod(typeof(HexBridge).GetMethod("OnStartGameProcessPrefix", BindingFlags.Public | BindingFlags.Static));
            // GameProcessLogic.StartGameProcess is static in the real client.
            var procFlags = (flags | BindingFlags.Static) | BindingFlags.DeclaredOnly;
            foreach (Type procType in procTypes)
            {
                foreach (MethodInfo m in procType.GetMethods(procFlags))
                {
                    if (m.Name != "StartGameProcess" || m.GetParameters().Length != 0) continue;
                    if (!PatchedLauncherMethods.Contains(m)) { harmony.Patch(m, startPre, null, null, null); PatchedLauncherMethods.Add(m); added++; }
                    procHooked++;
                }
                foreach (string evName in new[] { "GameProcessStarted", "GameProcessExited" })
                {
                    EventInfo ev = procType.GetEvent(evName, flags | BindingFlags.Static);
                    if (ev == null || !SubscribedLauncherEvents.Add(ev)) continue;
                    string methodName = evName == "GameProcessStarted" ? "OnGameProcessStarted" : "OnGameProcessExited";
                    MethodInfo cb = typeof(HexBridge).GetMethod(methodName, BindingFlags.Public | BindingFlags.Static);
                    if (cb == null) continue;
                    try { ev.AddEventHandler(null, Delegate.CreateDelegate(ev.EventHandlerType, cb)); }
                    catch (Exception ex) { Log("Subscribe " + evName + " failed: " + ex.Message); }
                }
            }
            if (gettersFound && procHooked > 0)
            {
                _launcherGetterHooksInstalled = 1;
                Log("ClientConfiguration launcher getter and GameProcessLogic.StartGameProcess prefix hooks applied (new patches=" + added + ", StartGameProcess targets=" + procHooked + ").");
            }
        }
        catch (Exception ex)
        {
            Log("EnsureLauncherGetterHooks error: " + ex.Message);
        }
    }

    public static void OnGameProcessStarted()
    {
        Interlocked.Exchange(ref _inGameProcess, 1);
    }

    public static void OnGameProcessExited()
    {
        Interlocked.Exchange(ref _inGameProcess, 0);
    }

    public static void OnStartGameProcessPrefix()
    {
        Interlocked.Exchange(ref _inGameProcess, 1);
        try
        {
            lock (SyncLock)
            {
                EnsureLauncherConfigInMemory();
                string sample = "<unread>";
                foreach (Type cfgType in GetLoadedTypes("ClientCore.ClientConfiguration"))
                {
                    PropertyInfo pi = cfgType.GetProperty("Instance", BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static);
                    object inst = pi != null ? pi.GetValue(null, null) : null;
                    PropertyInfo ep = cfgType.GetProperty("ExtraExeCommandLineParameters", BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance);
                    if (inst != null && ep != null) { sample = Convert.ToString(ep.GetValue(inst, null)); break; }
                }
                Log("StartGameProcess prefix ensured launch params: " + sample);
            }
        }
        catch (Exception ex)
        {
            Log("OnStartGameProcessPrefix error: " + ex.Message);
        }
    }

    public static void OnGetExtraExeCommandLineParameters(ref string __result)
    {
        try
        {
            string cur = __result ?? "";
            if (cur.IndexOf("-i=HEXCore.syx", StringComparison.OrdinalIgnoreCase) >= 0) return;
            string mask = "255";
            Match m = Regex.Match(cur, @"AFFINITY:(\d+)");
            if (m.Success) mask = m.Groups[1].Value;
            __result = LauncherExtraParams(mask);
        }
        catch { }
    }

    public static void OnGetGameLauncherExecutableName(ref string __result)
    {
        try { __result = "SyringeEx.exe"; }
        catch { }
    }

    public static void OnRefreshSettings()
    {
        try { lock (SyncLock) { EnsureLauncherConfigInMemory(); } }
        catch { }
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
        Type labelType = xnaAsm != null ? xnaAsm.GetType("Rampastring.XNAUI.XNAControls.XNALabel") : null;
        if (ddType == null || cbType == null || labelType == null)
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

        if (!isSkirmish)
        {
            // Use the existing second-row slot; no further reduction of the map preview.
            const string pauseName = "mp" + IniHexPauseKey;
            object pause;
            if (!children.TryGetValue(pauseName, out pause))
            {
                pause = CreateCheckBox(cbType, wm, gameOptionsIni, pauseName, IniHexPauseKey,
                                       "允许联机暂停（F5）", 994, 312, 184);
                AddChild(lobby, pause);
                HookNativeLobbyEvent(lobby, pause, "ChkBox_CheckedChanged", "CheckedChanged");
            }
            entry.PauseCb = pause;
        }

#if !HEX_NO_TEST_MODE
        string testName = pref + IniHexTestKey;
        object cb = children.ContainsKey(testName) ? children[testName] : null;
        if (cb == null)
        {
            // In MP the player panel already has a matching empty 64px extension (y=288..352).
            cb = CreateCheckBox(cbType, wm, gameOptionsIni, testName, IniHexTestKey,
                                "测试模式", isSkirmish ? 994 : 644, 312, 120);
            if (isSkirmish) SetCheckBox(cb, ReadSkirmishBoolOption(testName, false));
            AddChild(lobby, cb);
            HookNativeLobbyEvent(lobby, cb, "ChkBox_CheckedChanged", "CheckedChanged");
        }
        entry.TestCb = cb;
#endif

        for (int idx = 0; idx < Choices.Length; idx++)
        {
            ChoiceSpec spec = Choices[idx];
            string dropName = isSkirmish ? spec.DropName : spec.DropName.Replace("Hex", "mpHex");
            string textLabelName = isSkirmish ? spec.LabelName : spec.LabelName.Replace("lblHex", "lblMpHex");
            int yDrop = idx == 0 ? 278 : 312;
            int yText = idx == 0 ? 280 : 314;

            if (!children.ContainsKey(textLabelName))
            {
                object tl = NewLabel(labelType, wm, textLabelName, spec.DisplayText, 800, yText, refFont);
                AddChild(lobby, tl);
            }

            object drop = children.ContainsKey(dropName) ? children[dropName] : null;
            if (drop == null)
            {
                drop = CreateDropDown(ddType, wm, gameOptionsIni, dropName, spec.ItemsCsv,
                                      spec.DefaultIndex, spec.SpawnOption, spec.DisplayText,
                                      884, yDrop, 100, 23, true);
                if (isSkirmish)
                {
                    int savedIdx = ReadSkirmishChoiceIndex(spec);
                    SetProp(drop, "UserSelectedIndex", savedIdx);
                    SetProp(drop, "HostSelectedIndex", savedIdx);
                    SetProp(drop, "SelectedIndex", savedIdx);
                }
                AddChild(lobby, drop);
                HookNativeLobbyEvent(lobby, drop, "Dropdown_SelectedIndexChanged", "SelectedIndexChanged");
                SetToolTip(drop, spec.ToolTip);
            }

            ChoiceBinding found = Bindings.FirstOrDefault(x => ReferenceEquals(x.Lobby, lobby) && x.Spec == spec);
            if (found == null)
                Bindings.Add(new ChoiceBinding { Lobby = lobby, Drop = drop, Spec = spec });
            else
                found.Drop = drop;
        }
        if (!isSkirmish) RestoreRoomParams(entry);
    }

    private static void SyncLobbyControlsState(object lobby)
    {
        SyncLobbyLocks(lobby);
        foreach (ChoiceBinding b in Bindings)
        {
            if (!ReferenceEquals(b.Lobby, lobby) || b.Drop == null) continue;
            int idx = Convert.ToInt32(GetProp(b.Drop, "SelectedIndex"));
            if (idx >= 0 && idx < b.Spec.Values.Length) continue;
            int def = b.Spec.DefaultIndex;
            SetProp(b.Drop, "SelectedIndex", def);
            SetProp(b.Drop, "UserSelectedIndex", def);
            SetProp(b.Drop, "HostSelectedIndex", def);
        }
    }

    private static void SyncLobbyLocks(object lobby)
    {
        bool editable = IsSkirmishLobby(lobby) || IsLobbyHost(lobby);
        const string lockSuffix = "（联机由房主统一设定）";
        foreach (ChoiceBinding b in Bindings)
        {
            if (!ReferenceEquals(b.Lobby, lobby) || b.Drop == null) continue;
            SetProp(b.Drop, "InputEnabled", editable);
            SetProp(b.Drop, "AllowDropDown", editable);
            SetToolTip(b.Drop, b.Spec.ToolTip + (editable ? "" : lockSuffix));
        }
        LobbyEntry entry = FindLobbyEntry(lobby);
        if (entry != null)
        {
            if (entry.BuyDrop != null)
            {
                SetProp(entry.BuyDrop, "InputEnabled", editable);
                SetProp(entry.BuyDrop, "AllowDropDown", editable);
                SetToolTip(entry.BuyDrop, "购买轮次：0=不可购买；1=原版一轮；2~4=买满普通-稀有-炫彩3张算一轮，剩余轮次重置后从普通重新购买" + (editable ? "" : lockSuffix));
            }
            if (entry.TestCb != null)
            {
                SetProp(entry.TestCb, "AllowChanges", editable);
                SetProp(entry.TestCb, "InputEnabled", editable);
                SetToolTip(entry.TestCb, "开启后本局显示“测试 +30”按钮（每席位限1次，发30张卡并加60次重抽）；联机开启需房主同步、全员一致" + (editable ? "" : lockSuffix));
            }
            if (entry.PauseCb != null)
            {
                SetProp(entry.PauseCb, "AllowChanges", editable);
                SetProp(entry.PauseCb, "InputEnabled", editable);
                SetToolTip(entry.PauseCb, "实验功能：允许参战玩家按 F5 暂停或恢复游戏，替代嘲讽 1。需全员支持且设置一致。" + (editable ? "" : lockSuffix));
            }
        }
    }

    private static int NearestOptionIndex(ChoiceSpec spec, int value)
    {
        int best = spec.DefaultIndex;
        int bestDist = int.MaxValue;
        for (int i = 0; i < spec.Values.Length; i++)
        {
            int d = Math.Abs(spec.Values[i] - value);
            if (d < bestDist) { bestDist = d; best = i; }
        }
        return best;
    }

    private static int ReadSkirmishChoiceIndex(ChoiceSpec spec)
    {
        string rawVal = ReadSkirmishRawValue(spec.SpawnOption);
        int v;
        if (rawVal != null && int.TryParse(rawVal, NumberStyles.Integer, CultureInfo.InvariantCulture, out v))
            return NearestOptionIndex(spec, v);
        string rawLegacy = ReadSkirmishRawValue(spec.LegacyProxyKey);
        if (rawLegacy != null && int.TryParse(rawLegacy, NumberStyles.Integer, CultureInfo.InvariantCulture, out v))
            return NearestOptionIndex(spec, v);
        return spec.DefaultIndex;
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

    private static object CreateCheckBox(Type cbType, object wm, object ini, string name, string spawnOption,
                                         string text, int x, int y, int width)
    {
        object cb = Activator.CreateInstance(cbType, new object[] { wm });
        SetProp(cb, "Name", name);
        ApplyIniAttr(cb, ini, "Text", text);
        ApplyIniAttr(cb, ini, "SpawnIniOption", spawnOption);
        ApplyIniAttr(cb, ini, "EnabledSpawnIniValue", "1");
        ApplyIniAttr(cb, ini, "DisabledSpawnIniValue", "0");
        ApplyIniAttr(cb, ini, "Checked", "False");
        SetClientRect(cb, x, y, width, 22);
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
