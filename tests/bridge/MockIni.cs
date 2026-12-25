using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

namespace Rampastring.Tools
{
    public class IniFile
    {
        public string FileName { get; private set; }
        private readonly List<string> sectionOrder = new List<string>();
        private readonly Dictionary<string, Dictionary<string, string>> data =
            new Dictionary<string, Dictionary<string, string>>(StringComparer.OrdinalIgnoreCase);

        public IniFile(string filePath)
        {
            FileName = filePath;
            Parse();
        }

        private void Parse()
        {
            if (!File.Exists(FileName)) return;
            string current = "";
            foreach (string raw in File.ReadAllLines(FileName))
            {
                string line = raw.Trim();
                if (line.Length == 0 || line.StartsWith(";")) continue;
                if (line.StartsWith("[") && line.Contains("]"))
                {
                    current = line.Substring(1, line.IndexOf(']') - 1);
                    if (!data.ContainsKey(current))
                    {
                        data[current] = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
                        sectionOrder.Add(current);
                    }
                    continue;
                }
                int eq = line.IndexOf('=');
                if (eq <= 0) continue;
                SetStringValue(current, line.Substring(0, eq).Trim(), line.Substring(eq + 1).Trim());
            }
        }

        public void SetStringValue(string section, string key, string value)
        {
            if (!data.ContainsKey(section))
            {
                data[section] = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
                sectionOrder.Add(section);
            }
            data[section][key] = value;
        }

        public string GetStringValue(string section, string key, string defaultValue)
        {
            if (!data.ContainsKey(section) || !data[section].ContainsKey(key)) return defaultValue;
            return data[section][key];
        }

        public int GetIntValue(string section, string key, int defaultValue)
        {
            int v;
            return int.TryParse(GetStringValue(section, key, null), out v) ? v : defaultValue;
        }

        public void WriteIniFile()
        {
            var sb = new StringBuilder();
            foreach (string sec in sectionOrder)
            {
                sb.Append('[').Append(sec).Append("]\r\n");
                foreach (var kv in data[sec]) sb.Append(kv.Key).Append('=').Append(kv.Value).Append("\r\n");
                sb.Append("\r\n");
            }
            string dir = Path.GetDirectoryName(FileName);
            if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
            File.WriteAllText(FileName, sb.ToString(), new UTF8Encoding(false));
        }
    }
}
