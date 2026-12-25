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
            HexBridge.Init(bridgeDir);
            return 0;
        }
        catch (Exception ex)
        {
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

    private sealed class RefComparer : IEqualityComparer<object>
    {
        public new bool Equals(object x, object y) { return ReferenceEquals(x, y); }
        public int GetHashCode(object obj) { return RuntimeHelpers.GetHashCode(obj); }
    }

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
    private static readonly HashSet<object> WiredProxies = new HashSet<object>(new RefComparer());
    private static readonly object SyncLock = new object();
    private static string _bridgeDir = "";
    private static object _thumbTexture = null;
    private static Type _assetLoaderType = null;
    private static MethodInfo _createTextureMethod = null;

    private static Assembly _harmonyAssembly = null;

    public static void Init(string bridgeDir)
    {
        _bridgeDir = bridgeDir == null ? "" : bridgeDir;
        AppDomain.CurrentDomain.AssemblyResolve += OnAssemblyResolve;
        EnsureHarmonyLoaded();
        EnsureLauncherConfigInMemory();
        ApplyPatches();
    }

    private static Assembly EnsureHarmonyLoaded()
    {
        if (_harmonyAssembly != null) return _harmonyAssembly;
        // Reuse any already-loaded 0Harmony assembly first so MonoMod never sees two copies of its types.
        Assembly existing = FindAssembly("0Harmony");
        if (existing != null)
        {
            _harmonyAssembly = existing;
            return _harmonyAssembly;
        }
        string p = Path.Combine(_bridgeDir, "0Harmony.dll");
        // LoadFrom (path identity) ensures CLR unifies LoadFrom and Load-context binds to ONE Assembly instance.
        _harmonyAssembly = Assembly.LoadFrom(p);
        return _harmonyAssembly;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void ApplyPatches()
    {
        Assembly clientAssembly = null;
        foreach (Assembly a in AppDomain.CurrentDomain.GetAssemblies())
        {
            string n = a.GetName().Name;
            if (n == "clientdx" || n == "clientogl" || n == "clientxna") clientAssembly = a;
        }
        Type skirmishType = clientAssembly != null ? clientAssembly.GetType("DTAClient.DXGUI.Multiplayer.GameLobby.SkirmishLobby") : null;
        Type mpType = clientAssembly != null ? clientAssembly.GetType("DTAClient.DXGUI.Multiplayer.GameLobby.MultiplayerGameLobby") : null;
        if (skirmishType == null || mpType == null)
        {
            Log("Lobby types not found in client assembly; hooks skipped.");
            return;
        }

        var harmony = new Harmony("mo.hextech.launcher.panel");
        var postfix = new HarmonyMethod(typeof(HexBridge).GetMethod("OnLobbySwitchOn", BindingFlags.Public | BindingFlags.Static));
        MethodInfo sm = skirmishType.GetMethod("SwitchOn", BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance);
        MethodInfo mm = mpType.GetMethod("SwitchOn", BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance);
        if (sm != null) harmony.Patch(sm, null, postfix, null, null);
        if (mm != null) harmony.Patch(mm, null, postfix, null, null);

        // Re-align slider locks/positions right after native Refresh / ChangeMap update DropDowns lists.
        var refreshPostfix = new HarmonyMethod(typeof(HexBridge).GetMethod("OnMpLobbyRefresh", BindingFlags.Public | BindingFlags.Static));
        var changeMapPostfix = new HarmonyMethod(typeof(HexBridge).GetMethod("OnLobbyChangeMap", BindingFlags.Public | BindingFlags.Static));
        var patched = new HashSet<MethodInfo>();
        foreach (string typeName in new[] { "DTAClient.DXGUI.Multiplayer.GameLobby.MultiplayerGameLobby",
                                            "DTAClient.DXGUI.Multiplayer.GameLobby.LANGameLobby",
                                            "DTAClient.DXGUI.Multiplayer.GameLobby.CnCNetGameLobby",
                                            "DTAClient.DXGUI.Multiplayer.GameLobby.GameLobbyBase" })
        {
            Type t = clientAssembly.GetType(typeName);
            if (t == null) continue;
            foreach (MethodInfo m in t.GetMethods(BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance | BindingFlags.DeclaredOnly))
            {
                if (!patched.Add(m)) continue;
                if (m.Name == "Refresh" && m.GetParameters().Length == 1)
                    harmony.Patch(m, null, refreshPostfix, null, null);
                else if (m.Name == "ChangeMap")
                    harmony.Patch(m, null, changeMapPostfix, null, null);
            }
        }
        Log("Bridge installed; SwitchOn/Refresh/ChangeMap hooks applied.");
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

    public static void OnLobbySwitchOn(object __instance)
    {
        if (__instance == null) return;
        try
        {
            lock (SyncLock)
            {
                EnsureLauncherConfigInMemory();
                EnsureLobbyControls(__instance);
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
            lock (SyncLock) SyncLobbySliders(__instance);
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
            lock (SyncLock) SyncLobbySliders(__instance);
        }
        catch (Exception ex)
        {
            Log("OnLobbyChangeMap error: " + ex.Message);
        }
    }

    private static void SyncLobbySliders(object lobby)
    {
        foreach (SliderBinding b in Bindings)
            if (ReferenceEquals(b.Lobby, lobby)) SyncFromProxy(b);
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
            // Keep CWD aligned to game root so Syringe's FindDLLs("*.dll") scans game root and relative -i= paths resolve.
            string gameRoot = GetGameRootPath().TrimEnd('\\', '/');
            if (Directory.Exists(gameRoot)) Environment.CurrentDirectory = gameRoot;
            setStr.Invoke(ini, new object[] { "Settings", "GameLauncherExecutableName", "SyringeEx.exe" });
            // Explicit -i= injection from MO-Hextech\Runtime keeps HEXCore.dll and MOExperience.dll out of game root,
            // so vanilla Syringe.exe launched from original MentalOmegaClient.exe never auto-loads Hextech.
            setStr.Invoke(ini, new object[] { "Settings", "ExtraCommandLineParams",
                " -i=MO-Hextech\\Runtime\\HEXCore.dll -i=MO-Hextech\\Runtime\\MOExperience.dll --args=\"-SPAWN -CD -SPEEDCONTROL -LOG -AFFINITY:" + mask + "\" --nodetach" });
        }
        catch (Exception ex)
        {
            Log("EnsureLauncherConfigInMemory error: " + ex.Message);
        }
    }

    private static void EnsureLobbyControls(object lobby)
    {
        string lobbyName = Convert.ToString(GetProp(lobby, "Name"));
        bool isSkirmish = lobbyName == "SkirmishLobby";
        if (!isSkirmish && lobbyName != "MultiplayerGameLobby") return;

        string pref = isSkirmish ? "" : "mp";

        Dictionary<string, object> children = FindChildrenByName(lobby);
        object wm = GetProp(lobby, "WindowManager");
        object gameOptionsIni = GetProp(lobby, "GameOptionsIni");
        if (wm == null) return;

        // Native types resolved from already loaded assemblies in this AppDomain.
        Assembly clientAsm = lobby.GetType().Assembly;
        Type ddType = clientAsm.GetType("DTAClient.DXGUI.Multiplayer.GameLobby.GameLobbyDropDown");
        Type cbType = clientAsm.GetType("DTAClient.DXGUI.Multiplayer.GameLobby.GameLobbyCheckBox");
        Assembly xnaAsm = FindAssembly("Rampastring.XNAUI");
        Type trackType = xnaAsm != null ? xnaAsm.GetType("Rampastring.XNAUI.XNAControls.XNATrackbar") : null;
        Type labelType = xnaAsm != null ? xnaAsm.GetType("Rampastring.XNAUI.XNAControls.XNALabel") : null;
        if (ddType == null || cbType == null || trackType == null || labelType == null)
        {
            Log("Control types unavailable for " + lobbyName);
            return;
        }

        object refLabel = children.ContainsKey("lblUnitCount") ? children["lblUnitCount"] : null;
        object refFont = refLabel != null ? GetProp(refLabel, "FontIndex") : null;

        // Panel layout in memory only: GameOptionsPanel/PlayerOptionsPanel bottom 288 -> 352,
        // MapPreviewBox moved to y=364 with bottom unchanged at 670 (12px gap kept both times).
        SetClientRectByName(children, "PlayerOptionsPanel", null, null, 406, 340);
        SetClientRectByName(children, "GameOptionsPanel", null, null, 406, 340);
        SetClientRectByName(children, "MapPreviewBox", 378, 364, 800, 306);

        // 1. P2 buy rounds visible dropdown (in DropDowns list so native write/sync/preset applies).
        string buyName = pref + "HexBuyRounds";
        string buyLabelName = isSkirmish ? "lblHexBuyRounds" : "lblMpHexBuyRounds";
        if (!children.ContainsKey(buyLabelName))
        {
            object lbl = NewLabel(labelType, wm, buyLabelName, "购买卡轮次", 994, 280, refFont);
            AddChild(lobby, lbl);
        }
        if (!children.ContainsKey(buyName))
        {
            object buyDrop = CreateDropDown(ddType, wm, gameOptionsIni, buyName, "0,1,2,3,4", 1,
                                            "HexBuyRounds", "购买卡轮次", 1068, 278, 100, 23, true);
            // Native LoadSettings ran during Initialize (before SwitchOn), so restore saved skirmish index here.
            if (isSkirmish)
            {
                int savedBuy = ReadSkirmishOptionIndex(buyName, 1, 0, 4);
                SetProp(buyDrop, "UserSelectedIndex", savedBuy);
                SetProp(buyDrop, "HostSelectedIndex", savedBuy);
                SetProp(buyDrop, "SelectedIndex", savedBuy);
            }
            AddChild(lobby, buyDrop);
            AddToListField(lobby, "DropDowns", buyDrop);
            HookNativeLobbyEvent(lobby, buyDrop, "Dropdown_SelectedIndexChanged", "SelectedIndexChanged");
            SetToolTip(buyDrop, "购买轮次：0=不可购买；1=原版一轮；2~4=买满普通-稀有-炫彩3张算一轮，剩余轮次重置后从普通重新购买");
        }

        // 2. P4 test mode checkbox (in CheckBoxes list so native write/sync/memory applies).
        string testName = pref + "HexTestMode";
        if (!children.ContainsKey(testName))
        {
            object cb = CreateCheckBox(cbType, wm, gameOptionsIni, testName, 994, 312);
            if (isSkirmish)
            {
                bool savedTest = ReadSkirmishBoolOption(testName, false);
                SetProp(cb, "UserChecked", savedTest);
                SetProp(cb, "HostChecked", savedTest);
                SetProp(cb, "Checked", savedTest);
            }
            AddChild(lobby, cb);
            AddToListField(lobby, "CheckBoxes", cb);
            HookNativeLobbyEvent(lobby, cb, "ChkBox_CheckedChanged", "CheckedChanged");
            SetToolTip(cb, "开启后本局显示“测试 +30”按钮（每席位限1次，发30张卡并加60次重抽）；联机开启需房主同步、全员一致");
        }

        // 3. P1 & P3 sliders + value labels + hidden native dropdown proxies.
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
                // XNATrackbar.ParseAttributeFromINI reads values from ini[Name] rather than value arg,
                // so MinValue/MaxValue/Value MUST be assigned directly via properties (in this order).
                SetProp(track, "MinValue", spec.Min);
                SetProp(track, "MaxValue", spec.Max);
                SetProp(track, "Value", spec.DefaultValue);
                SetProp(track, "BackgroundTexture", LoadTexture(gameOptionsIni, "trackbarbg.png"));
                AddChild(lobby, track);
                EnsureAccentThumb(track);
            }

            object proxy = children.ContainsKey(proxyName) ? children[proxyName] : null;
            bool newProxy = proxy == null;
            if (newProxy)
            {
                proxy = CreateDropDown(ddType, wm, gameOptionsIni, proxyName, BuildRangeList(spec.Min, spec.Max),
                                       spec.DefaultValue, spec.SpawnOption, spec.DisplayText,
                                       -300, -300, 80, 23, false);
                // Restore saved skirmish index from native SkirmishSettings.ini BEFORE wiring native change handler.
                if (isSkirmish)
                {
                    int savedIdx = ReadSkirmishOptionIndex(proxyName, spec.DefaultValue - spec.Min, 0, spec.Max - spec.Min);
                    SetProp(proxy, "UserSelectedIndex", savedIdx);
                    SetProp(proxy, "HostSelectedIndex", savedIdx);
                    SetProp(proxy, "SelectedIndex", savedIdx);
                }
                AddChild(lobby, proxy);
                AddToListField(lobby, "DropDowns", proxy);
                HookNativeLobbyEvent(lobby, proxy, "Dropdown_SelectedIndexChanged", "SelectedIndexChanged");
            }

            if (!WiredProxies.Contains(proxy))
            {
                WiredProxies.Add(proxy);
                object boundLabel = valueLabel != null ? valueLabel : FindChildByName(lobby, labelName);
                var b = new SliderBinding { Lobby = lobby, Track = track, Label = boundLabel, Proxy = proxy, Spec = spec };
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
        // Match native GameLobbyBase.Initialize: IsMultiplayer stays default (false), attributes applied in order.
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
        try { ApplyIniAttr(ctrl, null, "ToolTip", text); }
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

    private static void AddToListField(object lobby, string fieldName, object item)
    {
        FieldInfo f = FindFieldDeep(lobby.GetType(), fieldName);
        if (f == null) return;
        IList list = f.GetValue(lobby) as IList;
        if (list != null && !list.Contains(item)) list.Add(item);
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

    private static void EnsureAccentThumb(object track)
    {
        try
        {
            if (_thumbTexture == null)
            {
                if (_assetLoaderType == null)
                    _assetLoaderType = FindTypeInAssembly("Rampastring.XNAUI", "Rampastring.XNAUI.AssetLoader");
                if (_assetLoaderType == null) return;
                if (_createTextureMethod == null)
                    _createTextureMethod = _assetLoaderType.GetMethods().FirstOrDefault(m =>
                        m.Name == "CreateTexture" && m.IsStatic && m.GetParameters().Length == 3 &&
                        m.GetParameters()[0].ParameterType == typeof(int) && m.GetParameters()[1].ParameterType == typeof(int));
                if (_createTextureMethod == null) return;
                Type colorType = _createTextureMethod.GetParameters()[2].ParameterType;
                object color = Activator.CreateInstance(colorType, new object[] { 235, 185, 70, 255 });
                _thumbTexture = _createTextureMethod.Invoke(null, new[] { (object)10, (object)22, color });
            }
            if (_thumbTexture != null) SetProp(track, "ButtonTexture", _thumbTexture);
        }
        catch { }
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

    private static object FindChildByName(object parent, string name)
    {
        object children = GetProp(parent, "Children");
        if (children is IEnumerable)
        {
            foreach (object c in (IEnumerable)children)
                if (name.Equals(GetProp(c, "Name") as string, StringComparison.Ordinal)) return c;
        }
        return null;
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
        FieldInfo f = FindFieldDeep(t, name);
        return f != null ? f.GetValue(o) : null;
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
            File.AppendAllText(path, line, System.Text.Encoding.UTF8);
        }
        catch { }
    }
}
