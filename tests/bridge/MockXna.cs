using System;
using System.Collections.Generic;

namespace Microsoft.Xna.Framework
{
    public struct Color
    {
        public int R, G, B, A;
        public Color(int r, int g, int b, int a) { R = r; G = g; B = b; A = a; }
    }
}

namespace Rampastring.XNAUI
{
    using Rampastring.XNAUI.XNAControls;

    public static class AssetLoader
    {
        public static List<string> LoadedNames = new List<string>();
        public static object LoadTexture(string name)
        {
            LoadedNames.Add(name);
            return new object();
        }
        public static int LastCreateWidth, LastCreateHeight;
        public static Texture2D LastCreated;
        public static Texture2D CreateTexture(Microsoft.Xna.Framework.Color color, int width, int height)
        {
            LastCreateWidth = width;
            LastCreateHeight = height;
            LastCreated = new Texture2D();
            return LastCreated;
        }
    }

    public class Texture2D { }
}

namespace Rampastring.XNAUI.XNAControls
{
    public class MockRect
    {
        public int X, Y, W, H;
        public MockRect(int x, int y, int w, int h) { X = x; Y = y; W = w; H = h; }
    }

    public class XNAControl
    {
        public string Name { get; set; }
        public object WindowManager { get; set; }
        public List<XNAControl> Children { get; private set; }
        public MockRect ClientRectangle { get; set; }
        public bool Visible { get; set; }
        public bool Enabled { get; set; }
        public bool InputEnabled { get; set; }
        public string Text { get; set; }
        public string ToolTip { get; set; }
        public int X
        {
            get { return ClientRectangle != null ? ClientRectangle.X : 0; }
            set { var r = ClientRectangle ?? new MockRect(0, 0, 0, 0); ClientRectangle = new MockRect(value, r.Y, r.W, r.H); }
        }
        public int Y
        {
            get { return ClientRectangle != null ? ClientRectangle.Y : 0; }
            set { var r = ClientRectangle ?? new MockRect(0, 0, 0, 0); ClientRectangle = new MockRect(r.X, value, r.W, r.H); }
        }
        public int Width { get; set; }
        public int Height { get; set; }

        public XNAControl(object wm)
        {
            WindowManager = wm;
            Children = new List<XNAControl>();
            ClientRectangle = new MockRect(0, 0, 0, 0);
            Enabled = true;
            InputEnabled = true;
            Visible = true;
        }
        public void AddChild(XNAControl child) { if (!Children.Contains(child)) Children.Add(child); }
        public void Enable() { Enabled = true; }
        public virtual void ParseAttributeFromINI(object iniFile, string key, string value)
        {
            if (key == "Text") Text = value;
        }
    }

    public class XNAPanel : XNAControl
    {
        public XNAPanel(object wm) : base(wm) { }
    }

    public class XNATrackbar : XNAPanel
    {
        private int _min, _max = 10, _val;
        public int MinValue { get { return _min; } set { _min = value; } }
        public int MaxValue { get { return _max; } set { _max = value; } }
        public object ButtonTexture { get; set; }
        public object BackgroundTexture { get; set; }
        public event EventHandler ValueChanged;
        public XNATrackbar(object wm) : base(wm) { }
        public int Value
        {
            get { return _val; }
            set
            {
                if (value > MaxValue) value = MaxValue;
                if (value < MinValue) value = MinValue;
                int old = _val;
                _val = value;
                if (_val != old && ValueChanged != null) ValueChanged(this, EventArgs.Empty);
            }
        }
    }

    public class XNALabel : XNAControl
    {
        public object FontIndex { get; set; }
        public XNALabel(object wm) : base(wm) { FontIndex = 0; }
    }
}
