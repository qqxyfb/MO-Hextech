using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using Rampastring.Tools;
using Rampastring.XNAUI.XNAControls;

namespace DTAClient.Online
{
    public enum QueuedMessageType { Normal = 0, GameOption = 3, InstantMessage = 13 }

    public class SentCtcp
    {
        public string Message;
        public int QmType;
        public int Priority;
    }

    public class Channel
    {
        public List<SentCtcp> Sent = new List<SentCtcp>();
        public void SendCTCPMessage(string message, QueuedMessageType qmType, int priority)
        {
            Sent.Add(new SentCtcp { Message = message, QmType = (int)qmType, Priority = priority });
        }
    }

    public class ChannelCTCPEventArgs : EventArgs
    {
        public string UserName { get; set; }
        public string Message { get; set; }
    }
}

namespace DTAClient.DXGUI.Multiplayer.GameLobby
{
    public enum DropDownDataWriteMode { Index, Boolean, String, MapCode }

    public class MockItem
    {
        public string Text { get; set; }
        public object Tag { get; set; }
    }

    public class GameLobbyDropDown : XNAControl
    {
        public string OptionName { get; set; }
        public int HostSelectedIndex { get; set; }
        public int UserSelectedIndex { get; set; }
        public bool AllowDropDown { get; set; }
        public List<MockItem> Items { get; private set; }
        private int _selectedIndex = -1;
        private DropDownDataWriteMode dataWriteMode = DropDownDataWriteMode.Boolean;
        private string spawnIniOption = "";

        public event EventHandler SelectedIndexChanged;

        public int SelectedIndex
        {
            get { return _selectedIndex; }
            set
            {
                int old = _selectedIndex;
                _selectedIndex = value;
                if (_selectedIndex != old && SelectedIndexChanged != null)
                    SelectedIndexChanged(this, EventArgs.Empty);
            }
        }

        public GameLobbyDropDown(object wm) : base(wm)
        {
            Items = new List<MockItem>();
            AllowDropDown = true;
        }

        public override void ParseAttributeFromINI(object iniObj, string key, string value)
        {
            switch (key)
            {
                case "Items":
                    foreach (var s in value.Split(',')) Items.Add(new MockItem { Text = s, Tag = null });
                    return;
                case "DataWriteMode":
                    dataWriteMode = value.ToUpper() == "INDEX" ? DropDownDataWriteMode.Index : DropDownDataWriteMode.String;
                    return;
                case "SpawnIniOption":
                    spawnIniOption = value;
                    return;
                case "DefaultIndex":
                    SelectedIndex = int.Parse(value);
                    HostSelectedIndex = SelectedIndex;
                    UserSelectedIndex = SelectedIndex;
                    return;
                case "OptionName":
                    OptionName = value;
                    return;
            }
            base.ParseAttributeFromINI(iniObj, key, value);
        }

        public void ApplySpawnIniCode(IniFile spawnIni)
        {
            if (spawnIniOption.Length == 0 || SelectedIndex < 0 || SelectedIndex >= Items.Count) return;
            spawnIni.SetStringValue("Settings", spawnIniOption, Items[SelectedIndex].Text);
        }

        public void SimulateUserSelect(int idx)
        {
            if (!AllowDropDown || !InputEnabled) return;
            SelectedIndex = idx;
            UserSelectedIndex = idx;
        }
    }

    public class GameLobbyCheckBox : XNAControl
    {
        public bool IsMultiplayer { get; set; }
        public bool HostChecked { get; set; }
        public bool UserChecked { get; set; }
        public bool AllowChanges { get; set; }
        private bool _checked;
        private string spawnIniOption = "";
        private string enabledSpawnIniValue = "True";
        private string disabledSpawnIniValue = "False";

        public event EventHandler CheckedChanged;

        public bool Checked
        {
            get { return _checked; }
            set
            {
                bool old = _checked;
                _checked = value;
                if (_checked != old && CheckedChanged != null) CheckedChanged(this, EventArgs.Empty);
            }
        }

        public GameLobbyCheckBox(object wm) : base(wm) { AllowChanges = true; }

        public override void ParseAttributeFromINI(object iniObj, string key, string value)
        {
            switch (key)
            {
                case "SpawnIniOption": spawnIniOption = value; return;
                case "EnabledSpawnIniValue": enabledSpawnIniValue = value; return;
                case "DisabledSpawnIniValue": disabledSpawnIniValue = value; return;
                case "Checked":
                    bool b = value.Equals("True", StringComparison.OrdinalIgnoreCase) || value == "1";
                    Checked = b;
                    HostChecked = b;
                    UserChecked = b;
                    return;
            }
            base.ParseAttributeFromINI(iniObj, key, value);
        }

        public void ApplySpawnINICode(IniFile spawnIni)
        {
            if (spawnIniOption.Length == 0) return;
            spawnIni.SetStringValue("Settings", spawnIniOption, Checked ? enabledSpawnIniValue : disabledSpawnIniValue);
        }

        public void SimulateUserToggle()
        {
            if (!AllowChanges || !InputEnabled) return;
            Checked = !Checked;
            UserChecked = Checked;
        }
    }

    public class GameLobbyBase : XNAControl
    {
        public List<GameLobbyCheckBox> CheckBoxes { get; private set; }
        public List<GameLobbyDropDown> DropDowns { get; private set; }
        protected bool disableGameOptionUpdateBroadcast = false;
        public IniFile GameOptionsIni { get; set; }
        public string SpawnPath { get; set; }
        public int NativeOnGameOptionChangedCount { get; set; }

        public GameLobbyBase(object wm, string name, IniFile sharedIni) : base(wm)
        {
            Name = name;
            CheckBoxes = new List<GameLobbyCheckBox>();
            DropDowns = new List<GameLobbyDropDown>();
            GameOptionsIni = sharedIni;
        }

        [MethodImpl(MethodImplOptions.NoInlining)]
        public virtual void SwitchOn() { Enable(); }

        [MethodImpl(MethodImplOptions.NoInlining)]
        public void Dropdown_SelectedIndexChanged(object sender, EventArgs e)
        {
            if (disableGameOptionUpdateBroadcast) return;
            var dd = (GameLobbyDropDown)sender;
            dd.HostSelectedIndex = dd.SelectedIndex;
            OnGameOptionChanged();
        }

        [MethodImpl(MethodImplOptions.NoInlining)]
        public void ChkBox_CheckedChanged(object sender, EventArgs e)
        {
            if (disableGameOptionUpdateBroadcast) return;
            var cb = (GameLobbyCheckBox)sender;
            cb.HostChecked = cb.Checked;
            OnGameOptionChanged();
        }

        [MethodImpl(MethodImplOptions.NoInlining)]
        public virtual void OnGameOptionChanged()
        {
            NativeOnGameOptionChangedCount++;
        }

        [MethodImpl(MethodImplOptions.NoInlining)]
        public virtual void ChangeMap(object gameMode, object map) { }

        [MethodImpl(MethodImplOptions.NoInlining)]
        public virtual void WriteSpawnIniAdditions(IniFile iniFile) { }

        public void WriteSpawnIni()
        {
            if (System.IO.File.Exists(SpawnPath)) System.IO.File.Delete(SpawnPath);
            var ini = new IniFile(SpawnPath);
            ini.SetStringValue("Settings", "Scenario", "spawnmap.ini");
            WriteSpawnIniAdditions(ini);
            foreach (var cb in CheckBoxes) cb.ApplySpawnINICode(ini);
            foreach (var dd in DropDowns) dd.ApplySpawnIniCode(ini);
            ini.WriteIniFile();
        }
    }

    public class SkirmishLobby : GameLobbyBase
    {
        public string SkirmishSettingsPath { get; set; }
        public SkirmishLobby(object wm, IniFile sharedIni) : base(wm, "SkirmishLobby", sharedIni) { }

        [MethodImpl(MethodImplOptions.NoInlining)]
        public void SaveSettings()
        {
            if (System.IO.File.Exists(SkirmishSettingsPath)) System.IO.File.Delete(SkirmishSettingsPath);
            var ini = new IniFile(SkirmishSettingsPath);
            ini.SetStringValue("Settings", "Map", "abc123");
            foreach (var dd in DropDowns)
                ini.SetStringValue("GameOptions", dd.Name, dd.UserSelectedIndex.ToString());
            foreach (var cb in CheckBoxes)
                ini.SetStringValue("GameOptions", cb.Name, cb.Checked.ToString());
            ini.WriteIniFile();
        }
    }

    public abstract class MultiplayerGameLobby : GameLobbyBase
    {
        public bool IsHost;
        public readonly List<string> Chat = new List<string>();
        public bool FailChat;
        protected void RecordChat(string message)
        {
            Chat.Add(message);
            if (FailChat) throw new System.InvalidOperationException();
        }
        public MultiplayerGameLobby(object wm, string name, IniFile sharedIni, bool isHost) : base(wm, name, sharedIni) { IsHost = isHost; }

        [MethodImpl(MethodImplOptions.NoInlining)]
        public override void OnGameOptionChanged() { base.OnGameOptionChanged(); }

        [MethodImpl(MethodImplOptions.NoInlining)]
        public void Refresh(bool isHost)
        {
            IsHost = isHost;
            foreach (var dd in DropDowns)
            {
                dd.InputEnabled = isHost;
                if (isHost) dd.SelectedIndex = dd.UserSelectedIndex;
            }
            foreach (var cb in CheckBoxes) cb.AllowChanges = isHost;
        }

        public abstract void HostLaunchGame();

        [MethodImpl(MethodImplOptions.NoInlining)]
        public override void WriteSpawnIniAdditions(IniFile iniFile)
        {
            base.WriteSpawnIniAdditions(iniFile);
            iniFile.SetStringValue("Settings", "Protocol", "2");
        }
    }

    public class LANGameLobby : MultiplayerGameLobby
    {
        public List<string> BroadcastedMessages = new List<string>();
        public int NativeLanHandledCount = 0;
        public LANGameLobby(object wm, IniFile sharedIni, bool isHost) : base(wm, "MultiplayerGameLobby", sharedIni, isHost) { }
        [MethodImpl(MethodImplOptions.NoInlining)] public void SetUp(bool host, object endpoint, object client) { IsHost = host; }
        [MethodImpl(MethodImplOptions.NoInlining)] public void PostJoin() { }
        [MethodImpl(MethodImplOptions.NoInlining)] public void Clear() { }
        private void SendChatMessage(string message) { RecordChat(message); }

        [MethodImpl(MethodImplOptions.NoInlining)]
        public void BroadcastMessage(string message)
        {
            if (!IsHost) return;
            BroadcastedMessages.Add(message);
        }

        public int HostLaunchCount = 0;
        [MethodImpl(MethodImplOptions.NoInlining)]
        public override void HostLaunchGame()
        {
            HostLaunchCount++;
        }

        [MethodImpl(MethodImplOptions.NoInlining)]
        private void HandleMessageFromServer(string message)
        {
            NativeLanHandledCount++;
        }
    }

    public class CnCNetGameLobby : MultiplayerGameLobby
    {
        private DTAClient.Online.Channel channel = new DTAClient.Online.Channel();
        private string hostName = "HostPlayer";
        public int NativeCtcpHandledCount = 0;
        public int HostLaunchCount = 0;
        [MethodImpl(MethodImplOptions.NoInlining)]
        public void Channel_UserAdded(object sender, EventArgs e) { }
        public DTAClient.Online.Channel ChannelRef { get { return channel; } }

        public CnCNetGameLobby(object wm, IniFile sharedIni, bool isHost) : base(wm, "MultiplayerGameLobby", sharedIni, isHost) { }
        [MethodImpl(MethodImplOptions.NoInlining)] public void OnJoined() { }
        [MethodImpl(MethodImplOptions.NoInlining)] public void Clear() { }
        private void SendChatMessage(string message) { RecordChat(message); }

        [MethodImpl(MethodImplOptions.NoInlining)]
        public override void HostLaunchGame()
        {
            HostLaunchCount++;
        }

        [MethodImpl(MethodImplOptions.NoInlining)]
        private void Channel_CTCPReceived(object sender, DTAClient.Online.ChannelCTCPEventArgs e)
        {
            NativeCtcpHandledCount++;
        }
    }
}
