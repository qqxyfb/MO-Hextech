using System;
using Rampastring.Tools;

namespace ClientCore
{
    public class ClientConfiguration
    {
        private static ClientConfiguration _instance = new ClientConfiguration();
        private IniFile clientDefinitionsIni;
        private string _path;
        public static Action OnInstanceRead;
        public static ClientConfiguration Instance
        {
            get
            {
                if (OnInstanceRead != null) OnInstanceRead();
                return _instance;
            }
        }

        public string ExtraExeCommandLineParameters
        {
            get { return clientDefinitionsIni.GetStringValue("Settings", "ExtraCommandLineParams", ""); }
        }

        public string GameLauncherExecutableName
        {
            get { return clientDefinitionsIni.GetStringValue("Settings", "GameLauncherExecutableName", ""); }
        }

        public void RefreshSettings()
        {
            if (_path != null) clientDefinitionsIni = new IniFile(_path);
        }

        public static void InitWithPath(string path)
        {
            _instance = new ClientConfiguration(path);
        }
        private ClientConfiguration() { }
        private ClientConfiguration(string path)
        {
            _path = path;
            clientDefinitionsIni = new IniFile(path);
        }
    }

    public static class ProgramConstants
    {
        public static string GamePath = "";
    }
}

namespace ClientGUI
{
    using System.Reflection;

    public class GameProcessLogic
    {
        public static string LastLaunchArguments = "";
        public static event Action GameProcessStarted;
        public static event Action GameProcessExited;

        public static void StartGameProcess()
        {
            // Matches real ClientGUI.GameProcessLogic: static method, raises GameProcessStarted after launch.
            var f = typeof(ClientCore.ClientConfiguration).GetField("clientDefinitionsIni", BindingFlags.NonPublic | BindingFlags.Instance);
            var ini = (IniFile)f.GetValue(ClientCore.ClientConfiguration.Instance);
            LastLaunchArguments = ini.GetStringValue("Settings", "ExtraCommandLineParams", "");
            if (GameProcessStarted != null) GameProcessStarted();
        }

        public static void SimulateGameProcessExited()
        {
            if (GameProcessExited != null) GameProcessExited();
        }
    }
}
