using System;
using System.Drawing;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;

public class ResourceCheck {
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode)]
    static extern IntPtr LoadLibraryEx(string path, IntPtr file, uint flags);
    [DllImport("kernel32.dll")]
    static extern IntPtr FindResource(IntPtr module, IntPtr id, IntPtr type);
    [DllImport("kernel32.dll")]
    static extern bool FreeLibrary(IntPtr module);

    static uint MixId(string name) {
        byte[] raw = Encoding.ASCII.GetBytes(name.ToUpperInvariant());
        int tail = raw.Length % 4;
        byte[] bytes = new byte[(raw.Length + 3) / 4 * 4];
        raw.CopyTo(bytes, 0);
        if (tail != 0) {
            bytes[raw.Length] = (byte)tail;
            for (int i = raw.Length + 1; i < bytes.Length; i++) bytes[i] = raw[raw.Length - tail];
        }
        uint crc = uint.MaxValue;
        foreach (byte value in bytes) {
            crc ^= value;
            for (int bit = 0; bit < 8; bit++)
                crc = (crc >> 1) ^ ((crc & 1) == 0 ? 0u : 0xedb88320u);
        }
        return ~crc;
    }

    public static void Check(string path) {
        IntPtr module = LoadLibraryEx(path, IntPtr.Zero, 2);
        if (module == IntPtr.Zero) throw new Exception("Cannot open DLL");
        try {
            foreach (int id in new int[]{101,102,103,104,105,106,107,108,109,110,111,112,113,201,202,203})
                if (FindResource(module,(IntPtr)id,(IntPtr)10) != IntPtr.Zero) throw new Exception("Embedded asset " + id);
            if (FindResource(module,(IntPtr)301,(IntPtr)10) == IntPtr.Zero) throw new Exception("Missing Lua license");
        } finally { FreeLibrary(module); }

        string[] names = {"sfrlab.png","sfrdefault.png","sfrcard.png","sfframe.png","sfactive_default.png",
            "sfindicator_ring.png","sfindicator_target.png","sfindicator_arrow.png","Cards.wav","Select.wav","Available.wav",
            "AreaAttack.shp","AutoBoard.shp"};
        Array.Sort(names, (a,b) => unchecked((int)MixId(a)).CompareTo(unchecked((int)MixId(b))));
        using (var reader = new BinaryReader(File.OpenRead(Path.Combine(Path.GetDirectoryName(path),"Starfall.mix")))) {
            if (reader.ReadUInt32()!=0 || reader.ReadUInt16()!=names.Length) throw new Exception("Invalid MIX header");
            long start = 10 + 12*names.Length;
            if (start + reader.ReadUInt32()!=reader.BaseStream.Length) throw new Exception("Invalid MIX length");
            for (int i=0; i<names.Length; i++) {
                string name=names[i];
                reader.BaseStream.Position=10+12*i;
                if (reader.ReadUInt32()!=MixId(name)) throw new Exception("Missing entry " + name);
                uint offset=reader.ReadUInt32(), length=reader.ReadUInt32();
                if (length==0 || start+offset+length>reader.BaseStream.Length) throw new Exception("Invalid entry "+name);
                reader.BaseStream.Position=start+offset;
                byte[] data=reader.ReadBytes(checked((int)length));
                if (name.EndsWith(".png")) {
                    using (var stream=new MemoryStream(data)) using (var image=new Bitmap(stream))
                        Console.WriteLine("{0}: {1}x{2}", name,image.Width,image.Height);
                } else if (name.EndsWith(".shp")) {
                    if (data.Length<56 || BitConverter.ToUInt16(data,0)!=0 || BitConverter.ToUInt16(data,2)!=52 ||
                        BitConverter.ToUInt16(data,4)!=32 || BitConverter.ToUInt16(data,6)!=2)
                        throw new Exception("Invalid button SHP "+name);
                    Console.WriteLine("{0}: 52x32, 2 frames",name);
                } else {
                    if (data.Length<12 || Encoding.ASCII.GetString(data,0,4)!="RIFF" ||
                        Encoding.ASCII.GetString(data,8,4)!="WAVE") throw new Exception("Invalid WAV "+name);
                    Console.WriteLine("{0}: {1} bytes",name,length);
                }
            }
        }
    }
}
