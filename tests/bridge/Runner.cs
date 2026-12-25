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

    static XNATrackbar Track(object lobby, string name) { return (XNATrackbar)Child(lobby, name); }
    static GameLobbyDropDown Drop(object lobby, string name) { return (GameLobbyDropDown)Child(lobby, name); }
    static GameLobbyCheckBox Chk(object lobby, string name) { return (GameLobbyCheckBox)Child(lobby, name); }

    static void InvokePrivate(object target, string name, params object[] args)
    {
        var m = target.GetType().GetMethod(name, BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance);
        m.Invoke(target, args);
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
        File.WriteAllText(skSetPath, "[Settings]\r\nMap=old\r\n[GameOptions]\r\nchkShortGame=True\r\nHexBuyRounds=3\r\ncmbHexExtraTimeProxy=7\r\nHexTestMode=True\r\n");

        var sharedIni = new IniFile(Path.Combine(root, "GameOptions.ini"));

        ClientCore.ClientConfiguration.InitWithPath(defsPath);
        ClientCore.ProgramConstants.GamePath = root + Path.DirectorySeparatorChar;
        var asmDta = typeof(SkirmishLobby).Assembly;
        Console.WriteLine("Mock client assembly full name: " + asmDta.FullName);

        var bridgeAsm = Assembly.LoadFrom(Path.Combine(bridgeDir, "HEX.SkirmishBridge.dll"));
        var bootType = bridgeAsm.GetType("HexBridgeBootstrap");
        int runRc = (int)bootType.GetMethod("Run").Invoke(null, new object[] { bridgeDir });
        Check(runRc == 0, "HexBridgeBootstrap.Run returns 0");

        var wm = new object();
        var sk = new SkirmishLobby(wm, sharedIni) { SpawnPath = Path.Combine(root, "spawn_sk.ini"), SkirmishSettingsPath = skSetPath };
        sk.DropDowns.Add(new GameLobbyDropDown(wm) { Name = "cmbCredits" });
        sk.CheckBoxes.Add(new GameLobbyCheckBox(wm) { Name = "chkShortGame", Checked = true });
        sk.DropDowns[0].ParseAttributeFromINI(sharedIni, "Items", "10000,20000");
        sk.DropDowns[0].ParseAttributeFromINI(sharedIni, "SpawnIniOption", "Credits");
        sk.DropDowns[0].ParseAttributeFromINI(sharedIni, "DefaultIndex", "0");
        sk.SwitchOn();

        Check(sk.DropDowns.Count == 1 && sk.CheckBoxes.Count == 1, "bridge controls do NOT enter native DropDowns/CheckBoxes lists");
        Check(Track(sk, "trbHexExtraTime").Value == 7 && Track(sk, "trbHexRerolls").Value == 2, "skirmish restores saved slider positions from SkirmishSettings.ini");
        Check(Drop(sk, "HexBuyRounds").SelectedIndex == 3 && Chk(sk, "HexTestMode").Checked, "skirmish restores saved buy dropdown and test checkbox");
        Check(Track(sk, "trbHexExtraTime").ButtonTexture != null &&
              object.ReferenceEquals(Track(sk, "trbHexExtraTime").ButtonTexture, Rampastring.XNAUI.AssetLoader.LastCreated) &&
              Rampastring.XNAUI.AssetLoader.LastCreateWidth == 10 && Rampastring.XNAUI.AssetLoader.LastCreateHeight == 22,
              "slider thumb uses corrected CreateTexture(Color, int, int) to generate 10x22 thumb");

        Track(sk, "trbHexExtraTime").Value = 5;
        Track(sk, "trbHexRerolls").Value = 8;
        Drop(sk, "HexBuyRounds").SimulateUserSelect(2);
        Chk(sk, "HexTestMode").SimulateUserToggle();
        sk.WriteSpawnIni();

        var spawnIni = new IniFile(sk.SpawnPath);
        Check(spawnIni.GetStringValue("Settings", "HexExtraTimeCards", "") == "5" &&
              spawnIni.GetStringValue("Settings", "HexRerollCount", "") == "8" &&
              spawnIni.GetStringValue("Settings", "HexBuyRounds", "") == "2" &&
              spawnIni.GetStringValue("Settings", "HexTestMode", "") == "0", "skirmish WriteSpawnIni writes all four Hex* keys in [Settings]");
        Check(spawnIni.GetStringValue("Settings", "Scenario", "") == "spawnmap.ini" &&
              spawnIni.GetStringValue("Settings", "Credits", "") != "", "native WriteSpawnIni keys still written");

        sk.SaveSettings();
        var savedIni = new IniFile(skSetPath);
        Check(savedIni.GetStringValue("Settings", "Map", "") == "abc123" &&
              savedIni.GetStringValue("GameOptions", "cmbCredits", "") != "" &&
              savedIni.GetStringValue("GameOptions", "chkShortGame", "") == "True", "SaveSettings preserves native skirmish settings keys");
        Check(savedIni.GetStringValue("GameOptions", "cmbHexExtraTimeProxy", "") == "5" &&
              savedIni.GetStringValue("GameOptions", "cmbHexRerollProxy", "") == "8" &&
              savedIni.GetStringValue("GameOptions", "HexBuyRounds", "") == "2" &&
              savedIni.GetStringValue("GameOptions", "HexTestMode", "") == "False", "SaveSettings persists bridge controls under expected keys");

        var sk2 = new SkirmishLobby(wm, sharedIni) { SpawnPath = Path.Combine(root, "spawn_sk2.ini"), SkirmishSettingsPath = skSetPath };
        sk2.SwitchOn();
        Check(Track(sk2, "trbHexExtraTime").Value == 5 && Track(sk2, "trbHexRerolls").Value == 8 &&
              Drop(sk2, "HexBuyRounds").SelectedIndex == 2 && !Chk(sk2, "HexTestMode").Checked, "fresh SkirmishLobby restores bridge values round-trip");

        Check(File.ReadAllBytes(defsPath).SequenceEqual(defsBefore), "ClientDefinitions.ini on disk never modified");
        var cfgIniField = typeof(ClientCore.ClientConfiguration).GetField("clientDefinitionsIni", BindingFlags.NonPublic | BindingFlags.Instance);
        var memIni = (IniFile)cfgIniField.GetValue(ClientCore.ClientConfiguration.Instance);
        Check(memIni.GetStringValue("Settings", "GameLauncherExecutableName", "") == "SyringeEx.exe" &&
              memIni.GetStringValue("Settings", "ExtraCommandLineParams", "").Contains("-i=MO-Hextech\\Runtime\\HEXCore.dll") &&
              memIni.GetStringValue("Settings", "ExtraCommandLineParams", "").Contains("-i=MO-Hextech\\Runtime\\MOExperience.dll"), "in-memory launcher config redirected to SyringeEx with -i= Runtime DLLs");

        var h = new CnCNetGameLobby(wm, sharedIni, true) { SpawnPath = Path.Combine(root, "spawn_cnc_host.ini") };
        h.SwitchOn();
        var c = new CnCNetGameLobby(wm, sharedIni, false) { SpawnPath = Path.Combine(root, "spawn_cnc_client.ini") };
        c.SwitchOn();
        Check(h.DropDowns.Count == 0 && c.DropDowns.Count == 0, "CnCNet native DropDowns counts unchanged by bridge");

        Track(h, "trbMpHexExtraTime").Value = 9;
        Track(h, "trbMpHexRerolls").Value = 10;
        Drop(h, "mpHexBuyRounds").SimulateUserSelect(4);
        Chk(h, "mpHexTestMode").SimulateUserToggle();

        var hxCtors = h.ChannelRef.Sent.Where(x => x.Message.StartsWith("HXOPT1 ", StringComparison.Ordinal)).ToList();
        Check(hxCtors.Count > 0, "CnCNet host broadcasts HXOPT1 custom CTCP on option changes");
        Check(hxCtors.All(x => x.QmType == 3 && x.Priority == 11), "HXOPT1 CTCP uses native GO qmType/priority parameters");

        string lastHx = hxCtors.Last().Message;
        InvokePrivate(c, "Channel_CTCPReceived", null, new DTAClient.Online.ChannelCTCPEventArgs { UserName = "HostPlayer", Message = lastHx });
        Check(c.NativeCtcpHandledCount == 0, "bridge HXOPT1 CTCP intercepted before native CTCP handlers");
        Check(Track(c, "trbMpHexExtraTime").Value == 9 && Track(c, "trbMpHexRerolls").Value == 10 &&
              Drop(c, "mpHexBuyRounds").SelectedIndex == 4 && Chk(c, "mpHexTestMode").Checked, "CnCNet non-host UI synced from HXOPT1");
        Check(!Track(c, "trbMpHexExtraTime").InputEnabled && !Drop(c, "mpHexBuyRounds").AllowDropDown &&
              !Drop(c, "mpHexBuyRounds").InputEnabled && !Chk(c, "mpHexTestMode").AllowChanges, "CnCNet non-host bridge controls locked");

        Track(c, "trbMpHexExtraTime").Value = 1;
        Check(Track(c, "trbMpHexExtraTime").Value == 9, "locked non-host trackbar reverts attempted drag to synced proxy value");
        c.Refresh(false);
        Check(!Track(c, "trbMpHexExtraTime").InputEnabled && Track(c, "trbMpHexExtraTime").Value == 9, "Refresh keeps non-host bridge controls locked and synced");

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

        InvokePrivate(c, "Channel_CTCPReceived", null, new DTAClient.Online.ChannelCTCPEventArgs { UserName = "HostPlayer", Message = "GO 1;2;3" });
        Check(c.NativeCtcpHandledCount == 1, "native non-HXOPT1 CTCP messages pass through to native handlers");

        InvokePrivate(c, "Channel_CTCPReceived", null, new DTAClient.Online.ChannelCTCPEventArgs { UserName = "OtherPlayer", Message = "HXOPT1 0;0;0;0" });
        Check(Track(c, "trbMpHexExtraTime").Value == 9 && c.NativeCtcpHandledCount == 1, "HXOPT1 from non-host sender ignored");

        var vanillaMixClient = new CnCNetGameLobby(wm, sharedIni, false) { SpawnPath = Path.Combine(root, "spawn_mix.ini") };
        vanillaMixClient.SwitchOn();
        vanillaMixClient.WriteSpawnIni();
        var mixIni = new IniFile(vanillaMixClient.SpawnPath);
        Check(mixIni.GetStringValue("Settings", "HexExtraTimeCards", "") == "0" &&
              mixIni.GetStringValue("Settings", "HexBuyRounds", "") == "1" &&
              mixIni.GetStringValue("Settings", "HexRerollCount", "") == "2" &&
              mixIni.GetStringValue("Settings", "HexTestMode", "") == "0", "non-host defaults match vanilla host spawn.ini defaults for mixed rooms");

        var lh = new LANGameLobby(wm, sharedIni, true) { SpawnPath = Path.Combine(root, "spawn_lan_host.ini") };
        lh.SwitchOn();
        var lc = new LANGameLobby(wm, sharedIni, false) { SpawnPath = Path.Combine(root, "spawn_lan_client.ini") };
        lc.SwitchOn();

        Track(lh, "trbMpHexExtraTime").Value = 6;
        Track(lh, "trbMpHexRerolls").Value = 4;
        Drop(lh, "mpHexBuyRounds").SimulateUserSelect(3);
        Chk(lh, "mpHexTestMode").SimulateUserToggle();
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
              lcIni.GetStringValue("Settings", "HexRerollCount", "") == lhIni.GetStringValue("Settings", "HexRerollCount", "") &&
              lcIni.GetStringValue("Settings", "HexTestMode", "") == lhIni.GetStringValue("Settings", "HexTestMode", ""), "host and non-host LAN spawn.ini four params identical");
        InvokePrivate(lc, "HandleMessageFromServer", "OPTS 1");
        Check(lc.NativeLanHandledCount == 1, "native non-HXOPT1 LAN messages pass through");

        Console.WriteLine("[ALL PASS] bridge integration assertions = " + passCount);
        return 0;
    }
}
