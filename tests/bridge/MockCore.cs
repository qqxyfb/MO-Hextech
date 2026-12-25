using Rampastring.Tools;

namespace ClientCore
{
    public class ClientConfiguration
    {
        private static ClientConfiguration _instance = new ClientConfiguration();
        private IniFile clientDefinitionsIni;
        public static ClientConfiguration Instance { get { return _instance; } }

        public static void InitWithPath(string path)
        {
            _instance = new ClientConfiguration(path);
        }
        private ClientConfiguration() { }
        private ClientConfiguration(string path)
        {
            clientDefinitionsIni = new IniFile(path);
        }
    }

    public static class ProgramConstants
    {
        public static string GamePath = "";
    }
}
