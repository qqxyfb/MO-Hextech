using System;
using System.IO;
using System.Linq;
using System.Reflection;
using Rampastring.Tools;
using Rampastring.XNAUI.XNAControls;
using DTAClient.DXGUI.Multiplayer.GameLobby;

public static class Runner
{
    static int passCount = 0;
    static void Check(bool cond, string name)
    {
        if (!cond) throw new Exception("FAIL: " + name);
        passCount++;
        Console.WriteLine("[PASS] " + name);
    }

    static XNAControl Child(object lobby, string name)
    {
        var l = (GameLobbyBase)lobby;
        return l.Children.FirstOrDefault(x => x.Name == name);
    }

    static GameLobbyDropDown Drop(object lobby, string name) { return (GameLobbyDropDown)Child(lobby, name); }
    static GameLobbyCheckBox Chk(object lobby, string name) { return (GameLobbyCheckBox)Child(lobby, name); }

    static void InvokePrivate(object target, string name, params object[] args)
    {
        var m = target.GetType().GetMethod(name, BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance);
        m.Invoke(target, args);
    }

    static string SpawnPause(GameLobbyBase lobby)
    {
        lobby.WriteSpawnIni();
        return new IniFile(lobby.SpawnPath).GetStringValue("Settings", "HexAllowPause", "");
    }

    static void Receive(CnCNetGameLobby lobby, string message, string sender = "HostPlayer")
    {
        InvokePrivate(lobby, "Channel_CTCPReceived", lobby.ChannelRef,
            new DTAClient.Online.ChannelCTCPEventArgs { UserName = sender, Message = message });
    }

    static void CheckPauseLayout(MultiplayerGameLobby lobby, bool testMode)
    {
        var pause = Chk(lobby, "mpHexAllowPause");
        Check(pause.Visible && pause.Text == "允许联机暂停（F5）" && pause.ToolTip.Contains("实验") &&
              !pause.Checked && pause.AllowChanges == lobby.IsHost && pause.InputEnabled == lobby.IsHost &&
              pause.ToolTip.Contains("联机由房主统一设定") == !lobby.IsHost && lobby.CheckBoxes.Count == 0,
              lobby.GetType().Name + " pause starts off, follows host lock and stays outside native options");
        var rect = pause.ClientRectangle;
        var rr = Drop(lobby, "mpHexRerollCount").ClientRectangle;
        var test = Chk(lobby, "mpHexTestMode");
        Check(rect.X >= rr.X + rr.W && rect.X + rect.W <= 1188 && rect.W >= 170 &&
              rect.Y >= 301 && rect.Y + rect.H <= 352 && (testMode ? test.X >= 368 &&
              test.X + test.ClientRectangle.W <= 774 && test.Y >= 288 && test.Y + test.ClientRectangle.H <= 352 : test == null),
              "pause and optional test checkbox fit existing panel extensions without overlap");
    }

    public static int Main(string[] args)
    {
        try { return MainInner(args); }
        catch (Exception ex) { Console.Error.WriteLine(ex.ToString()); return 99; }
    }

    static int MainInner(string[] args)
    {
        string root = Path.Combine(args[1], "game");
        Directory.CreateDirectory(Path.Combine(root, "Client"));
        string bridgeDir = Path.Combine(root, "Bridge");
        Directory.CreateDirectory(bridgeDir);

        string srcBridge = args[0];
        foreach (string f in new[] { "HEX.SkirmishBridge.dll", "0Harmony.dll" })
            File.Copy(Path.Combine(srcBridge, f), Path.Combine(bridgeDir, f), true);

        string defsPath = Path.Combine(root, "Resources", "ClientDefinitions.ini");
        Directory.CreateDirectory(Path.GetDirectoryName(defsPath));
        File.WriteAllBytes(defsPath, System.Text.Encoding.ASCII.GetBytes(
            "[Settings]\r\nGameLauncherExecutableName=Syringe.exe\r\nExtraCommandLineParams= --args=\"-SPAWN -CD -SPEEDCONTROL -LOG -AFFINITY:255\" --nodetach\r\n"));
        byte[] defsBefore = File.ReadAllBytes(defsPath);

        string skSetPath = Path.Combine(root, "Client", "SkirmishSettings.ini");
        File.WriteAllText(skSetPath, "[Settings]\r\nMap=old\r\n[GameOptions]\r\nchkShortGame=True\r\nHexBuyRounds=3\r\ncmbHexExtraTimeProxy=7\r\ncmbHexRerollProxy=9\r\nHexTestMode=True\r\n");

        var sharedIni = new IniFile(Path.Combine(root, "GameOptions.ini"));

        bool delayedConfig = Environment.GetEnvironmentVariable("HEX_MOCK_DELAY_CONFIG") == "1";
        if (!delayedConfig) ClientCore.ClientConfiguration.InitWithPath(defsPath);
        ClientCore.ProgramConstants.GamePath = root + Path.DirectorySeparatorChar;
        var asmDta = typeof(SkirmishLobby).Assembly;
        Console.WriteLine("Mock client assembly full name: " + asmDta.FullName);

        var bridgeAsm = Assembly.LoadFrom(Path.Combine(bridgeDir, "HEX.SkirmishBridge.dll"));
        var bootType = bridgeAsm.GetType("HexBridgeBootstrap");
        bool testMode = (bool)bootType.GetField("TestModeEnabled").GetRawConstantValue();
        Console.WriteLine("Test mode control: " + testMode);
        using (var client = System.Diagnostics.Process.GetCurrentProcess())
        using (var status = new BridgeStatus(client))
        {
            Check(status.Wait(client, 0) == 13, "no success before bridge initialization");
            bool loading = false, loaded = false, nested = false;
            ClientCore.ClientConfiguration.OnInstanceRead = delegate {
                if (loading) { nested = true; return; }
                if (loaded) return;
                loading = true;
                try
                {
                    AppDomain.CurrentDomain.DefineDynamicAssembly(new AssemblyName("ClientCore"),
                        System.Reflection.Emit.AssemblyBuilderAccess.Run);
                    loaded = true;
                }
                finally { loading = false; }
            };
            int runRc = (int)bootType.GetMethod("Run").Invoke(null, new object[] { bridgeDir });
            ClientCore.ClientConfiguration.OnInstanceRead = null;
            Check(loaded && !nested, "ClientCore load during configuration does not recursively read Instance");
            Check(runRc == 0, "HexBridgeBootstrap.Run returns 0");
            if (delayedConfig)
            {
                Check(status.Wait(client, 0) == 13, "late configuration does not report premature readiness");
                ClientCore.ClientConfiguration.InitWithPath(defsPath);
            }
            Check(status.Wait(client, 3000) == 0, "bridge ready for this client");
        }

        var wm = new object();
        var sk = new SkirmishLobby(wm, sharedIni) { SpawnPath = Path.Combine(root, "spawn_sk.ini"), SkirmishSettingsPath = skSetPath };
        sk.DropDowns.Add(new GameLobbyDropDown(wm) { Name = "cmbCredits" });
        sk.CheckBoxes.Add(new GameLobbyCheckBox(wm) { Name = "chkShortGame", Checked = true });
        sk.DropDowns[0].ParseAttributeFromINI(sharedIni, "Items", "10000,20000");
        sk.DropDowns[0].ParseAttributeFromINI(sharedIni, "SpawnIniOption", "Credits");
        sk.DropDowns[0].ParseAttributeFromINI(sharedIni, "DefaultIndex", "0");
        sk.SwitchOn();

        Check(sk.DropDowns.Count == 1 && sk.CheckBoxes.Count == 1, "bridge controls do NOT enter native DropDowns/CheckBoxes lists");
        var exDrop = Drop(sk, "HexExtraTimeCards");
        var rrDrop = Drop(sk, "HexRerollCount");
        Check(exDrop.Items.Count == 4 && exDrop.Items[0].Text == "0" && exDrop.Items[1].Text == "3" && exDrop.Items[2].Text == "6" && exDrop.Items[3].Text == "9" &&
              rrDrop.Items.Count == 6 && rrDrop.Items[0].Text == "0" && rrDrop.Items[5].Text == "10",
              "choice dropdowns contain exact option lists 0,3,6,9 and 0,2,4,6,8,10");
        Check(exDrop.SelectedIndex == 2 && rrDrop.SelectedIndex == 4, "legacy slider saved values migrate to nearest dropdown options (7->6, 9->8)");
        Check(Drop(sk, "HexBuyRounds").SelectedIndex == 3 && (testMode ? Chk(sk, "HexTestMode").Checked : Chk(sk, "HexTestMode") == null), "skirmish restores saved buy dropdown and test checkbox");
        Check(Child(sk, "trbHexExtraTime") == null && Child(sk, "lblHexExtraTimeValue") == null, "no trackbar or value label widgets created");
        Check(Child(sk, "lblHexParamNote") == null, "no bottom param note label created");
        Drop(sk, "HexExtraTimeCards").SimulateUserSelect(0);
        Drop(sk, "HexRerollCount").SimulateUserSelect(1);
        Drop(sk, "HexBuyRounds").SimulateUserSelect(1);
        if (testMode) Chk(sk, "HexTestMode").SimulateUserToggle();
        if (testMode && !Chk(sk, "HexTestMode").Checked) Chk(sk, "HexTestMode").SimulateUserToggle();

        Drop(sk, "HexExtraTimeCards").SimulateUserSelect(3);
        Drop(sk, "HexRerollCount").SimulateUserSelect(5);
        Drop(sk, "HexBuyRounds").SimulateUserSelect(2);
        if (testMode) Chk(sk, "HexTestMode").SimulateUserToggle();
        sk.WriteSpawnIni();

        var spawnIni = new IniFile(sk.SpawnPath);
        Check(spawnIni.GetStringValue("Settings", "HexExtraTimeCards", "") == "9" &&
              spawnIni.GetStringValue("Settings", "HexRerollCount", "") == "10" &&
              spawnIni.GetStringValue("Settings", "HexBuyRounds", "") == "2" &&
              spawnIni.GetStringValue("Settings", "HexTestMode", "") == (testMode ? "0" : ""), "skirmish WriteSpawnIni writes configured Hex* keys in [Settings]");
        Check(spawnIni.GetStringValue("Settings", "Scenario", "") == "spawnmap.ini" &&
              spawnIni.GetStringValue("Settings", "Credits", "") != "", "native WriteSpawnIni keys still written");

        sk.SaveSettings();
        var savedIni = new IniFile(skSetPath);
        Check(Child(sk, "HexAllowPause") == null && Child(sk, "mpHexAllowPause") == null &&
              spawnIni.GetStringValue("Settings", "HexAllowPause", "") == "" &&
              savedIni.GetStringValue("GameOptions", "HexAllowPause", "") == "" &&
              (!testMode || Chk(sk, "HexTestMode").X == 994), "skirmish has no pause option, spawn key or saved setting");
        Check(savedIni.GetStringValue("Settings", "Map", "") == "abc123" &&
              savedIni.GetStringValue("GameOptions", "cmbCredits", "") != "" &&
              savedIni.GetStringValue("GameOptions", "chkShortGame", "") == "True", "SaveSettings preserves native skirmish settings keys");
        Check(savedIni.GetStringValue("GameOptions", "HexExtraTimeCards", "") == "9" &&
              savedIni.GetStringValue("GameOptions", "HexRerollCount", "") == "10" &&
              savedIni.GetStringValue("GameOptions", "HexBuyRounds", "") == "2" &&
              savedIni.GetStringValue("GameOptions", "HexTestMode", "") == (testMode ? "False" : ""), "SaveSettings persists bridge controls under expected keys");

        var sk2 = new SkirmishLobby(wm, sharedIni) { SpawnPath = Path.Combine(root, "spawn_sk2.ini"), SkirmishSettingsPath = skSetPath };
        sk2.SwitchOn();
        Check(Drop(sk2, "HexExtraTimeCards").SelectedIndex == 3 && Drop(sk2, "HexRerollCount").SelectedIndex == 5 &&
              Drop(sk2, "HexBuyRounds").SelectedIndex == 2 && (testMode ? !Chk(sk2, "HexTestMode").Checked : Chk(sk2, "HexTestMode") == null), "fresh SkirmishLobby restores bridge values round-trip");

        Check(File.ReadAllBytes(defsPath).SequenceEqual(defsBefore), "ClientDefinitions.ini on disk never modified");
        var cfgIniField = typeof(ClientCore.ClientConfiguration).GetField("clientDefinitionsIni", BindingFlags.NonPublic | BindingFlags.Instance);
        var memIni = (IniFile)cfgIniField.GetValue(ClientCore.ClientConfiguration.Instance);
        Check(memIni.GetStringValue("Settings", "GameLauncherExecutableName", "") == "SyringeEx.exe" &&
              memIni.GetStringValue("Settings", "ExtraCommandLineParams", "").Contains("-i=HEXCore.syx") &&
              memIni.GetStringValue("Settings", "ExtraCommandLineParams", "").Contains("-i=MOExperience.syx") &&
              memIni.GetStringValue("Settings", "ExtraCommandLineParams", "").Contains("-i=Ares.dll") &&
              memIni.GetStringValue("Settings", "ExtraCommandLineParams", "").Contains("-i=cncnet5.dll") &&
              memIni.GetStringValue("Settings", "ExtraCommandLineParams", "").Contains("-i=cncnet5mo.dll"), "in-memory launcher config redirects to SyringeEx with Ares/cncnet and root .syx plugins");

        ClientCore.ClientConfiguration.Instance.RefreshSettings();
        string afterReloadExtra = ClientCore.ClientConfiguration.Instance.ExtraExeCommandLineParameters;
        Check(ClientCore.ClientConfiguration.Instance.GameLauncherExecutableName == "SyringeEx.exe" &&
              afterReloadExtra.Contains("-i=HEXCore.syx") &&
              afterReloadExtra.Contains("-i=MOExperience.syx") &&
              afterReloadExtra.Contains("-i=Ares.dll") &&
              afterReloadExtra.Contains("--args="),
              "after RefreshSettings reload from disk, launch property getters still supply -i= args");

        cfgIniField.SetValue(ClientCore.ClientConfiguration.Instance, new IniFile(defsPath));
        ClientGUI.GameProcessLogic.StartGameProcess();
        Check(ClientGUI.GameProcessLogic.LastLaunchArguments.Contains("-i=HEXCore.syx") &&
              ClientGUI.GameProcessLogic.LastLaunchArguments.Contains("-i=MOExperience.syx") &&
              ClientGUI.GameProcessLogic.LastLaunchArguments.Contains("-i=Ares.dll") &&
              ClientGUI.GameProcessLogic.LastLaunchArguments.Contains("--args="),
              "StartGameProcess prefix writes -i= into even a directly replaced INI field before launch args are built");

        string baseline = ClientGUI.GameProcessLogic.LastLaunchArguments;
        string autoLoadPath = Path.Combine(root, "AutoLoad_nolog.dll");
        Check(!baseline.Contains("AutoLoad_nolog.dll"), "missing AutoLoad is skipped");
        File.WriteAllBytes(autoLoadPath, new byte[0]);
        ClientGUI.GameProcessLogic.StartGameProcess();
        string withAutoLoad = baseline.Replace("-i=MOExperience.syx", "-i=AutoLoad_nolog.dll -i=MOExperience.syx");
        Check(ClientGUI.GameProcessLogic.LastLaunchArguments == withAutoLoad, "optional AutoLoad precedes MOExperience");
        ClientGUI.GameProcessLogic.StartGameProcess();
        Check(ClientGUI.GameProcessLogic.LastLaunchArguments == withAutoLoad, "repeat launch includes AutoLoad exactly once");
        File.Delete(autoLoadPath);
        ClientGUI.GameProcessLogic.StartGameProcess();
        Check(ClientGUI.GameProcessLogic.LastLaunchArguments == baseline, "removed AutoLoad is skipped on next launch");

        var h = new CnCNetGameLobby(wm, sharedIni, true) { SpawnPath = Path.Combine(root, "spawn_cnc_host.ini") };
        h.SwitchOn();
        var c = new CnCNetGameLobby(wm, sharedIni, false) { SpawnPath = Path.Combine(root, "spawn_cnc_client.ini") };
        c.SwitchOn();
        Check(h.DropDowns.Count == 0 && c.DropDowns.Count == 0, "CnCNet native DropDowns counts unchanged by bridge");
        CheckPauseLayout(h, testMode);
        CheckPauseLayout(c, testMode);
        Check(h.ChannelRef.Sent.Single().Message == "HXOPT1 0;1;2;0" && SpawnPause(h) == "0" && SpawnPause(c) == "0",
            "pause off keeps legacy four fields and writes explicit multiplayer zero");

        var bridgeType = bridgeAsm.GetType("HexBridge");
        const BindingFlags hidden = BindingFlags.NonPublic | BindingFlags.Static;
        var hostEntry = bridgeType.GetMethod("FindLobbyEntry", hidden).Invoke(null, new object[] { h });
        var lastSend = hostEntry.GetType().GetField("LastCustomBroadcastTicks");
        Action tick = delegate {
            lastSend.SetValue(hostEntry, DateTime.UtcNow.AddSeconds(-18).Ticks);
            bridgeType.GetMethod("HeartbeatTimerCallback", hidden).Invoke(null, new object[] { null });
        };
        for (int i = 0; i < 18; ++i) { h.OnGameOptionChanged(); tick(); }
        Check(h.ChannelRef.Sent.Count == 1, "unchanged native options and idle ticks never repeat HXOPT1");
        lastSend.SetValue(hostEntry, DateTime.UtcNow.Ticks);
        Drop(h, "mpHexExtraTimeCards").SimulateUserSelect(3);
        Drop(h, "mpHexRerollCount").SimulateUserSelect(5);
        Drop(h, "mpHexBuyRounds").SimulateUserSelect(4);
        if (testMode) Chk(h, "mpHexTestMode").SimulateUserToggle();

        lastSend.SetValue(hostEntry, DateTime.UtcNow.AddSeconds(-14).Ticks);
        h.OnGameOptionChanged();
        Check(h.ChannelRef.Sent.Count == 1, "no intermediate edits sent within 15 seconds");
        tick();
        Check(h.ChannelRef.Sent.Count == 2 && h.ChannelRef.Sent.Last().Message.StartsWith("HXOPT1 9;4;10;"),
            "next tick sends only the latest options");
        for (int i = 0; i < 4; ++i) h.Channel_UserAdded(null, EventArgs.Empty);
        h.OnGameOptionChanged();
        Check(h.ChannelRef.Sent.Count == 2, "new members do not bypass the 15-second limit");
        tick(); tick();
        Check(h.ChannelRef.Sent.Count == 3, "late joins coalesce into one unchanged snapshot");
        var hxCtors = h.ChannelRef.Sent.Where(x => x.Message.StartsWith("HXOPT1 ", StringComparison.Ordinal)).ToList();
        Check(hxCtors.Count > 0, "CnCNet host broadcasts HXOPT1 custom CTCP on option changes");
        Check(hxCtors.All(x => x.QmType == 13), "HXOPT1 CTCP uses INSTANT_MESSAGE(13) to bypass queue and never replace GO");

        string lastHx = hxCtors.Last().Message;
        Check(lastHx.EndsWith(testMode ? ";1" : ";0"), "host test flag matches build profile");
        InvokePrivate(c, "Channel_CTCPReceived", null, new DTAClient.Online.ChannelCTCPEventArgs { UserName = "HostPlayer", Message = lastHx });
        Check(c.NativeCtcpHandledCount == 0, "bridge HXOPT1 CTCP intercepted before native CTCP handlers");
        Check(Drop(c, "mpHexExtraTimeCards").SelectedIndex == 3 && Drop(c, "mpHexRerollCount").SelectedIndex == 5 &&
              Drop(c, "mpHexBuyRounds").SelectedIndex == 4 && (testMode ? Chk(c, "mpHexTestMode").Checked : Chk(c, "mpHexTestMode") == null), "CnCNet non-host UI synced from HXOPT1");
        Check(!string.IsNullOrEmpty(Drop(c, "mpHexExtraTimeCards").ToolTip) && Drop(c, "mpHexExtraTimeCards").ToolTip.Contains("联机由房主统一设定") &&
              !Drop(h, "mpHexExtraTimeCards").ToolTip.Contains("联机由房主统一设定"), "locked non-host dropdown ToolTip explains host control");
        Check(Child(c, "lblMpHexParamNote") == null, "no multiplayer bottom param note label created");
        Check(!Drop(c, "mpHexExtraTimeCards").InputEnabled && !Drop(c, "mpHexExtraTimeCards").AllowDropDown &&
              !Drop(c, "mpHexBuyRounds").AllowDropDown &&
              !Drop(c, "mpHexBuyRounds").InputEnabled && (!testMode || !Chk(c, "mpHexTestMode").AllowChanges), "CnCNet non-host bridge controls locked");

        Drop(c, "mpHexExtraTimeCards").SimulateUserSelect(1);
        Check(Drop(c, "mpHexExtraTimeCards").SelectedIndex == 3, "locked non-host dropdown ignores selection attempts");
        c.Refresh(false);
        Check(!Drop(c, "mpHexExtraTimeCards").InputEnabled && Drop(c, "mpHexExtraTimeCards").SelectedIndex == 3, "Refresh keeps non-host bridge controls locked and synced");

        h.WriteSpawnIni();
        c.WriteSpawnIni();
        var hIni = new IniFile(h.SpawnPath);
        var cIni = new IniFile(c.SpawnPath);
        Check(hIni.GetStringValue("Settings", "HexExtraTimeCards", "") == "9" &&
              hIni.GetStringValue("Settings", "HexExtraTimeCards", "") == cIni.GetStringValue("Settings", "HexExtraTimeCards", "") &&
              hIni.GetStringValue("Settings", "HexBuyRounds", "") == cIni.GetStringValue("Settings", "HexBuyRounds", "") &&
              hIni.GetStringValue("Settings", "HexRerollCount", "") == cIni.GetStringValue("Settings", "HexRerollCount", "") &&
              hIni.GetStringValue("Settings", "HexTestMode", "") == cIni.GetStringValue("Settings", "HexTestMode", ""), "host and non-host CnCNet spawn.ini four params identical");
        Check(hIni.GetStringValue("Settings", "Protocol", "") == "2", "native MultiplayerGameLobby WriteSpawnIniAdditions chain preserved");

        h.ChannelRef.Sent.Clear();
        lastSend.SetValue(hostEntry, DateTime.UtcNow.Ticks);
        Drop(h, "mpHexExtraTimeCards").SimulateUserSelect(2);
        h.HostLaunchGame();
        var flushCtors = h.ChannelRef.Sent.Where(x => x.Message.StartsWith("HXOPT1 ", StringComparison.Ordinal)).ToList();
        Check(h.HostLaunchCount == 1 && flushCtors.Count == 1 && flushCtors[0].Message.StartsWith("HXOPT1 6;4;10;") && flushCtors.All(x => x.QmType == 13),
            "HostLaunchGame prefix broadcasts final HXOPT1 instantly before native body queues START");

        var cLate = new CnCNetGameLobby(wm, sharedIni, false) { SpawnPath = Path.Combine(root, "spawn_cnc_late.ini") };
        Receive(cLate, "HXOPT1 9;3;8;1;1");
        Check(cLate.NativeCtcpHandledCount == 0, "HXOPT1 received before non-host controls exist is still intercepted");
        cLate.WriteSpawnIni();
        var lateIni = new IniFile(cLate.SpawnPath);
        Check(lateIni.GetStringValue("Settings", "HexExtraTimeCards", "") == "9" &&
              lateIni.GetStringValue("Settings", "HexAllowPause", "") == "1" &&
              lateIni.GetStringValue("Settings", "HexBuyRounds", "") == "3" &&
              lateIni.GetStringValue("Settings", "HexRerollCount", "") == "8" &&
              lateIni.GetStringValue("Settings", "HexTestMode", "") == (testMode ? "1" : ""), "non-host spawn.ini uses authoritative received host params even before controls are built");
        cLate.SwitchOn();
        Check(Chk(cLate, "mpHexAllowPause").Checked && !Chk(cLate, "mpHexAllowPause").AllowChanges &&
              Drop(cLate, "mpHexExtraTimeCards").SelectedIndex == 3 && Drop(cLate, "mpHexRerollCount").SelectedIndex == 4 &&
              Drop(cLate, "mpHexBuyRounds").SelectedIndex == 3 && (testMode ? Chk(cLate, "mpHexTestMode").Checked : Chk(cLate, "mpHexTestMode") == null),
              "late-created non-host bridge controls adopt cached host params on SwitchOn");

        InvokePrivate(c, "Channel_CTCPReceived", null, new DTAClient.Online.ChannelCTCPEventArgs { UserName = "HostPlayer", Message = "GO 1;2;3" });
        Check(c.NativeCtcpHandledCount == 1, "native non-HXOPT1 CTCP messages pass through to native handlers");

        InvokePrivate(c, "Channel_CTCPReceived", null, new DTAClient.Online.ChannelCTCPEventArgs { UserName = "OtherPlayer", Message = "HXOPT1 0;0;0;0" });
        Check(Drop(c, "mpHexExtraTimeCards").SelectedIndex == 3 && c.NativeCtcpHandledCount == 1, "HXOPT1 from non-host sender ignored");

        var hostPause = Chk(h, "mpHexAllowPause");
        var memberPause = Chk(c, "mpHexAllowPause");
        string legacy = "HXOPT1 6;4;10;" + (testMode ? "1" : "0");
        string extended = legacy + ";1";
        hostPause.SimulateUserToggle();
        Check(h.ChannelRef.Sent.Count == 1 && h.ChannelRef.Sent.Last().Message == legacy,
            "pause-only edit respects CnCNet throttle");
        tick();
        Check(h.ChannelRef.Sent.Count == 2 && h.ChannelRef.Sent.Last().Message == extended &&
              h.ChannelRef.Sent.Last().QmType == 13 && SpawnPause(h) == "1", "pause-only edit is sent on next eligible tick");
        h.HostLaunchGame();
        Check(h.ChannelRef.Sent.Count == 3 && h.ChannelRef.Sent.Last().Message == extended,
            "CnCNet launch flush includes pause independently of test flag");
        Receive(c, extended, "OtherPlayer");
        Receive(c, extended, null);
        Receive(c, legacy + ";2");
        Receive(c, extended + ";1");
        Check(!memberPause.Checked && SpawnPause(c) == "0", "missing sender, non-host and malformed extensions cannot enable pause");
        Receive(c, extended);
        memberPause.HostChecked = false;
        c.ChangeMap(null, null);
        memberPause.SimulateUserToggle();
        Check(memberPause.Checked && memberPause.HostChecked && memberPause.UserChecked && !memberPause.InputEnabled &&
              c.NativeOnGameOptionChangedCount == 0 && c.ChannelRef.Sent.Count == 0,
              "member pause is read-only after map changes; remote values never trigger native option changes");
        memberPause.Checked = false;
        Check(SpawnPause(c) == "1", "member spawn trusts cached pause despite local UI drift");
        c.Refresh(false);
        Check(memberPause.Checked && c.Children.Count(x => x.Name == "mpHexAllowPause") == 1, "refresh restores pause without duplication");
        hostPause.SimulateUserToggle();
        h.HostLaunchGame();
        Receive(c, h.ChannelRef.Sent.Last().Message);
        Check(h.ChannelRef.Sent.Last().Message == legacy && !memberPause.Checked && SpawnPause(c) == "0" && SpawnPause(h) == "0",
            "legacy snapshot clears previously enabled pause on both peers");

        Receive(cLate, legacy + ";0");
        Check(SpawnPause(cLate) == "0", "explicit zero extension clears pause");
        Receive(cLate, extended);
        cLate.Clear();
        cLate.SwitchOn();
        Check(!Chk(cLate, "mpHexAllowPause").Checked && SpawnPause(cLate) == "0" &&
              Drop(cLate, "mpHexBuyRounds").SelectedIndex == 1, "CnCNet Clear drops stale member cache in all builds");
        Receive(cLate, extended);
        var oldChannel = cLate.ChannelRef;
        typeof(CnCNetGameLobby).GetField("channel", BindingFlags.NonPublic | BindingFlags.Instance)
            .SetValue(cLate, new DTAClient.Online.Channel());
        cLate.Refresh(false);
        InvokePrivate(cLate, "Channel_CTCPReceived", oldChannel,
            new DTAClient.Online.ChannelCTCPEventArgs { UserName = "HostPlayer", Message = extended });
        Check(!Chk(cLate, "mpHexAllowPause").Checked && SpawnPause(cLate) == "0",
            "CnCNet channel replacement resets pause and rejects delayed snapshots from previous room");
        hostPause.SimulateUserToggle();
        h.Clear();
        h.SwitchOn();
        Check(!hostPause.Checked && h.ChannelRef.Sent.Last().Message == "HXOPT1 0;1;2;0" && SpawnPause(h) == "0",
            "reused CnCNet host starts off and sends immediately without stale throttling");

        var vanillaMixClient = new CnCNetGameLobby(wm, sharedIni, false) { SpawnPath = Path.Combine(root, "spawn_mix.ini") };
        vanillaMixClient.SwitchOn();
        vanillaMixClient.WriteSpawnIni();
        var mixIni = new IniFile(vanillaMixClient.SpawnPath);
        Check(mixIni.GetStringValue("Settings", "HexExtraTimeCards", "") == "0" &&
              mixIni.GetStringValue("Settings", "HexBuyRounds", "") == "1" &&
              mixIni.GetStringValue("Settings", "HexRerollCount", "") == "2" &&
              mixIni.GetStringValue("Settings", "HexTestMode", "") == (testMode ? "0" : ""), "non-host defaults match vanilla host spawn.ini defaults for mixed rooms");

        var lh = new LANGameLobby(wm, sharedIni, true) { SpawnPath = Path.Combine(root, "spawn_lan_host.ini") };
        lh.SwitchOn();
        var lc = new LANGameLobby(wm, sharedIni, false) { SpawnPath = Path.Combine(root, "spawn_lan_client.ini") };
        lc.SwitchOn();
        CheckPauseLayout(lh, testMode);
        CheckPauseLayout(lc, testMode);

        Drop(lh, "mpHexExtraTimeCards").SimulateUserSelect(2);
        Drop(lh, "mpHexRerollCount").SimulateUserSelect(2);
        Drop(lh, "mpHexBuyRounds").SimulateUserSelect(3);
        if (testMode) Chk(lh, "mpHexTestMode").SimulateUserToggle();
        var lanHx = lh.BroadcastedMessages.Where(m => m.StartsWith("HXOPT1 ", StringComparison.Ordinal)).ToList();
        Check(lanHx.Count > 0, "LAN host broadcasts HXOPT1 via BroadcastMessage");
        InvokePrivate(lc, "HandleMessageFromServer", lanHx.Last());
        Check(lc.NativeLanHandledCount == 0, "bridge HXOPT1 LAN message intercepted before native HandleMessageFromServer");
        lh.WriteSpawnIni();
        lc.WriteSpawnIni();
        var lhIni = new IniFile(lh.SpawnPath);
        var lcIni = new IniFile(lc.SpawnPath);
        Check(lcIni.GetStringValue("Settings", "HexExtraTimeCards", "") == "6" &&
              lcIni.GetStringValue("Settings", "HexExtraTimeCards", "") == lhIni.GetStringValue("Settings", "HexExtraTimeCards", "") &&
              lcIni.GetStringValue("Settings", "HexBuyRounds", "") == lhIni.GetStringValue("Settings", "HexBuyRounds", "") &&
              lcIni.GetStringValue("Settings", "HexRerollCount", "") == "4" &&
              lcIni.GetStringValue("Settings", "HexRerollCount", "") == lhIni.GetStringValue("Settings", "HexRerollCount", "") &&
              lcIni.GetStringValue("Settings", "HexTestMode", "") == lhIni.GetStringValue("Settings", "HexTestMode", ""), "host and non-host LAN spawn.ini four params identical");
        InvokePrivate(lc, "HandleMessageFromServer", "OPTS 1");
        Check(lc.NativeLanHandledCount == 1, "native non-HXOPT1 LAN messages pass through");

        lh.BroadcastedMessages.Clear();
        lh.HostLaunchGame();
        Check(lh.HostLaunchCount == 1 && lh.BroadcastedMessages.Any(m => m.StartsWith("HXOPT1 ", StringComparison.Ordinal)),
            "LAN HostLaunchGame prefix broadcasts final HXOPT1 before native launch");

        Chk(lh, "mpHexAllowPause").SimulateUserToggle();
        string lanExtended = "HXOPT1 6;3;4;" + (testMode ? "1" : "0") + ";1";
        Check(lh.BroadcastedMessages.Last() == lanExtended && SpawnPause(lh) == "1", "LAN host immediately broadcasts enabled pause");
        lh.BroadcastedMessages.Clear();
        lh.HostLaunchGame();
        Check(lh.BroadcastedMessages.Last() == lanExtended, "LAN launch flush preserves enabled pause");
        InvokePrivate(lc, "HandleMessageFromServer", lanExtended);
        Chk(lc, "mpHexAllowPause").SimulateUserToggle();
        Check(Chk(lc, "mpHexAllowPause").Checked && SpawnPause(lc) == "1" && lc.NativeOnGameOptionChangedCount == 0 &&
              lc.BroadcastedMessages.Count == 0, "LAN member mirrors pause without local changes or rebroadcast");
        Chk(lc, "mpHexAllowPause").Checked = false;
        Check(SpawnPause(lc) == "1", "LAN member spawn trusts cached pause");
        lc.Clear();
        lc.SwitchOn();
        Check(!Chk(lc, "mpHexAllowPause").Checked && SpawnPause(lc) == "0", "LAN Clear discards member snapshot");
        lc.Refresh(true);
        Chk(lc, "mpHexAllowPause").SimulateUserToggle();
        Check(SpawnPause(lc) == "1", "promoted LAN host can edit pause");

        string version = bridgeAsm.GetCustomAttribute<AssemblyInformationalVersionAttribute>().InformationalVersion;
        int expected = version == "dev" ? 0 : 1;
        Check(new MultiplayerGameLobby[] { h,c,lh,lc }.All(x => x.Chat.Count == 0), "no version chat on refresh, options or launch");
        lc.SetUp(false, null, null);
        Check(lc.Chat.Count == 0, "LAN client waits for PostJoin");
        Check(!Chk(lc, "mpHexAllowPause").InputEnabled && !Chk(lc, "mpHexAllowPause").Checked && SpawnPause(lc) == "0",
            "LAN SetUp as member clears and locks a previous host's pause");
        lh.SetUp(true, null, null);
        Check(!Chk(lh, "mpHexAllowPause").Checked && SpawnPause(lh) == "0", "LAN SetUp resets prior host pause");
        h.OnJoined(); c.OnJoined(); lc.PostJoin();
        c.OnJoined(); lc.PostJoin(); c.Refresh(false);
        foreach (var room in new MultiplayerGameLobby[] { h,c,lh,lc })
            Check(room.Chat.Count == expected && room.Chat.All(x => x == "[MO-Hextech] \u5f53\u524d\u7248\u672c\uff1a" + version),
                room.GetType().Name + " host=" + room.IsHost + " version chat once for " + version);
        c.Clear(); lc.Clear(); c.FailChat = true;
        c.OnJoined(); c.OnJoined(); lc.PostJoin();
        Check(c.Chat.Count == expected * 2 && lc.Chat.Count == expected * 2, "rejoin resets version; chat failure isolated without retry");
        Console.WriteLine("[ALL PASS] bridge integration assertions = " + passCount);
        return 0;
    }
}
