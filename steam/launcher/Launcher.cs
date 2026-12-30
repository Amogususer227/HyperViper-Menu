// SPDX-License-Identifier: GPL-3.0-or-later
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Drawing.Text;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Windows.Forms;
using Microsoft.Win32;

[assembly: AssemblyTitle("HyperViper Steam Launcher")]
[assembly: AssemblyProduct("HyperViper")]
[assembly: AssemblyVersion("1.0.0.0")]

namespace HyperViper.Steam
{
    // The window. Everything on it is drawn here, so it looks the same everywhere.
    sealed class Launcher : Form
    {
        sealed class Spot { public Rectangle At; public string Text; public Action Click; public bool Main, Chosen, Enabled = true; public float Glow; }
        static readonly Color Purple = Color.FromArgb(176, 70, 255), Dark = Color.FromArgb(13, 7, 22), Words = Color.FromArgb(245, 235, 255), Dim = Color.FromArgb(178, 160, 204),
            Green = Color.FromArgb(70, 229, 110), Red = Color.FromArgb(255, 75, 92);
        const string BepInExPage = "https://github.com/BepInEx/BepInEx/releases/tag/v5.4.23.6";
        readonly Installer installer; readonly List<Spot> spots = new List<Spot>(); readonly Timer timer = new Timer { Interval = 15 };
        readonly string setting = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "HyperViper", "steam-game-folder.txt");
        BotSettings bot; bool showCode;
        int tab; string message = ""; bool bad, running; float scale = 1; DateTime looked;

        Launcher()
        {
            Text = "HyperViper Steam Launcher"; FormBorderStyle = FormBorderStyle.FixedSingle; MaximizeBox = false; DoubleBuffered = true; BackColor = Dark; StartPosition = FormStartPosition.CenterScreen;
            using (var g = CreateGraphics()) scale = g.DpiX / 96;
            ClientSize = new Size((int)(760 * scale), (int)(470 * scale));
            try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch (Exception) { }
            using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream("HyperViper.dll")) using (var m = new MemoryStream()) { s.CopyTo(m); installer = new Installer(m.ToArray()); }
            Look();
            timer.Tick += (o, e) => Step(); timer.Start();
        }

        static IEnumerable<string> SteamFolders()
        {
            yield return Registry.GetValue(@"HKEY_CURRENT_USER\Software\Valve\Steam", "SteamPath", null) as string;
            yield return Registry.GetValue(@"HKEY_LOCAL_MACHINE\SOFTWARE\WOW6432Node\Valve\Steam", "InstallPath", null) as string;
        }
        void Look()
        {
            string chosen = null;
            try { chosen = File.ReadAllText(setting).Trim(); } catch (Exception) { }
            installer.Find(SteamFolders().Where(s => s != null).Select(s => s.Replace('/', '\\')), chosen);
            running = Process.GetProcessesByName("Gorilla Tag").Length > 0;
            bot = installer.HasBepInEx ? new BotSettings(installer.Game) : null; bot?.Read();
            // A code from an older version. The game mustn't be busy with the old one.
            if (bot != null && bot.On && bot.Code == "" && installer.UpToDate && !running) try { bot.ChangeCode(); } catch (Exception) { }
            looked = DateTime.UtcNow; Arrange();
        }
        void Say(string text, bool isBad = false) { message = text; bad = isBad; Arrange(); }
        void Try(Action what)
        {
            try { what(); }
            catch (UnauthorizedAccessException) { Say("Windows doesn't let me write in the game's folder. Close the game and try again.", true); }
            catch (Exception e) { Say(e.Message, true); }
            Look();
        }

        // ---- What the buttons do ----
        void Go() => Try(() =>
        {
            if (!installer.UpToDate)
            {
                if (running) { Say("Close Gorilla Tag first, so the menu can be updated.", true); return; }
                installer.Install();
            }
            Process.Start(new ProcessStartInfo("steam://rungameid/" + Installer.AppId) { UseShellExecute = true });
            Say("Steam is starting Gorilla Tag. Press F8 in the game to show or hide the menu.");
        });
        void Remove() => Try(() =>
        {
            if (running) { Say("Close Gorilla Tag first.", true); return; }
            installer.Remove(); Say("HyperViper is removed. Your other mods are still there.");
        });
        void Choose() => Try(() =>
        {
            using (var d = new FolderBrowserDialog { Description = "Choose the folder that has Gorilla Tag.exe in it", ShowNewFolderButton = false })
            {
                if (d.ShowDialog(this) != DialogResult.OK) return;
                if (!Installer.IsGame(d.SelectedPath)) { Say("Gorilla Tag.exe isn't in that folder.", true); return; }
                Directory.CreateDirectory(Path.GetDirectoryName(setting)); File.WriteAllText(setting, d.SelectedPath); Say("Folder saved.");
            }
        });
        void OpenFolder() => Try(() => Process.Start("explorer.exe", "\"" + installer.Game + "\""));
        void GetBepInEx() => Try(() => { Process.Start(new ProcessStartInfo(BepInExPage) { UseShellExecute = true }); Say("Get the file called win_x64, and unpack it into the game's folder."); });

        // ---- Layout, in points of a 760 x 470 window ----
        void Arrange()
        {
            var old = spots.ToDictionary(s => s.Text + s.At, s => s.Glow); spots.Clear();
            string[] names = { "Launch", "Bot Link", "Settings" };
            for (int i = 0; i < 3; i++) { int k = i; Add(20, 96 + 52 * i, 160, 44, names[i], () => { tab = k; message = ""; Arrange(); }, chosen: tab == i); }
            bool ready = installer.Game != null && installer.HasBepInEx;
            if (tab == 0)
            {
                string go = installer.Game == null ? "Choose Game Folder" : !installer.HasBepInEx ? "Get BepInEx" : installer.UpToDate ? "Launch" : installer.Installed ? "Update and Launch" : "Install and Launch";
                Add(228, 316, 504, 74, go, installer.Game == null ? Choose : ready ? (Action)Go : GetBepInEx, main: true);
            }
            if (tab == 1)
            {
                bool can = bot != null;
                Add(228, 166, 504, 54, can && bot.On ? "Bot is on" : "Bot is off", () => Try(() => { bot.Switch(!bot.On); Say(bot.On ? "This account now listens to your headset." : "The bot is off."); }), chosen: can && bot.On, enabled: can);
                Add(548, 236, 86, 62, showCode ? "Hide" : "Show", () => { showCode = !showCode; Arrange(); }, enabled: can && bot.Code != "");
                Add(646, 236, 86, 62, "New", () => Try(() => { bot.ChangeCode(); showCode = true; Say("Type the new code on your headset. The old one doesn't work any more."); }), enabled: can);
            }
            if (tab == 2)
            {
                Add(228, 170, 244, 48, "Choose Game Folder", Choose); Add(488, 170, 244, 48, "Open Game Folder", OpenFolder, enabled: installer.Game != null);
                Add(228, 232, 244, 48, "Remove HyperViper", Remove, enabled: installer.Installed); Add(488, 232, 244, 48, "Check Again", () => { Look(); Say("Checked."); });
            }
            foreach (var s in spots) if (old.TryGetValue(s.Text + s.At, out float glow)) s.Glow = glow;
            Invalidate();
        }
        void Add(int x, int y, int w, int h, string text, Action click, bool main = false, bool chosen = false, bool enabled = true) =>
            spots.Add(new Spot { At = new Rectangle(x, y, w, h), Text = text, Click = click, Main = main, Chosen = chosen, Enabled = enabled });
        Point Mouse(Point p) => new Point((int)(p.X / scale), (int)(p.Y / scale));
        protected override void OnMouseUp(MouseEventArgs e)
        {
            base.OnMouseUp(e);
            if (e.Button == MouseButtons.Left) spots.FirstOrDefault(s => s.Enabled && s.At.Contains(Mouse(e.Location)))?.Click();
        }
        void Step()
        {
            var p = Mouse(PointToClient(Cursor.Position)); bool changed = false, hand = false;
            foreach (var s in spots)
            {
                bool over = s.Enabled && ContainsFocus && s.At.Contains(p); hand |= over;
                float to = over ? 1 : 0, next = s.Glow + (to - s.Glow) * 0.22f;
                if (Math.Abs(next - s.Glow) > 0.002f) { s.Glow = next; changed = true; }
            }
            Cursor = hand ? Cursors.Hand : Cursors.Default;
            double since = (DateTime.UtcNow - looked).TotalSeconds;
            if (since > 3 && ContainsFocus || since > 1 && tab == 1 && Visible && WindowState != FormWindowState.Minimized) Look();
            if (changed) Invalidate();
        }

        // ---- Drawing ----
        static GraphicsPath Round(RectangleF r, float c)
        {
            var p = new GraphicsPath(); c *= 2;
            p.AddArc(r.X, r.Y, c, c, 180, 90); p.AddArc(r.Right - c, r.Y, c, c, 270, 90); p.AddArc(r.Right - c, r.Bottom - c, c, c, 0, 90); p.AddArc(r.X, r.Bottom - c, c, c, 90, 90); p.CloseFigure();
            return p;
        }
        static Color Mix(Color a, Color b, float t) => Color.FromArgb((int)(a.R + (b.R - a.R) * t), (int)(a.G + (b.G - a.G) * t), (int)(a.B + (b.B - a.B) * t));
        static void Fill(Graphics g, RectangleF r, float round, Color top, Color bottom)
        {
            using (var p = Round(r, round)) using (var b = new LinearGradientBrush(new RectangleF(r.X, r.Y - 1, r.Width, r.Height + 2), top, bottom, 90f)) g.FillPath(b, p);
        }
        static void Write(Graphics g, string text, float size, Color color, RectangleF r, bool bold = false, StringAlignment across = StringAlignment.Near, StringAlignment down = StringAlignment.Near)
        {
            using (var f = new Font("Segoe UI", size, bold ? FontStyle.Bold : FontStyle.Regular, GraphicsUnit.Pixel)) using (var b = new SolidBrush(color))
            using (var s = new StringFormat { Alignment = across, LineAlignment = down, Trimming = StringTrimming.EllipsisPath }) g.DrawString(text, f, b, r, s);
        }
        // The viper's head from the headset's launcher, in a 108 x 108 square
        public static void Logo(Graphics g, float x, float y, float size)
        {
            var was = g.Save(); g.TranslateTransform(x, y); g.ScaleTransform(size / 108, size / 108);
            Fill(g, new RectangleF(4, 4, 100, 100), 24, Color.FromArgb(140, 40, 230), Color.FromArgb(11, 6, 18));
            g.TranslateTransform(54, 57); g.ScaleTransform(1.35f, 1.35f); g.TranslateTransform(-54, -58);
            using (var white = new SolidBrush(Color.FromArgb(243, 234, 255))) g.FillPolygon(white, new[] { new PointF(30, 34), new PointF(45, 31), new PointF(54, 55), new PointF(63, 31), new PointF(78, 34), new PointF(60, 74), new PointF(48, 74) });
            using (var eye = new SolidBrush(Color.FromArgb(91, 18, 168))) { g.FillPolygon(eye, new[] { new PointF(37, 38), new PointF(44, 40), new PointF(43, 45) }); g.FillPolygon(eye, new[] { new PointF(71, 38), new PointF(64, 40), new PointF(65, 45) }); }
            using (var tongue = new Pen(Color.FromArgb(255, 59, 107), 2.4f) { StartCap = LineCap.Round, EndCap = LineCap.Round }) { g.DrawLine(tongue, 54, 74, 54, 81); g.DrawLine(tongue, 54, 81, 50, 85); g.DrawLine(tongue, 54, 81, 58, 85); }
            g.Restore(was);
        }
        void Light(Graphics g, int y, bool ok, string text, string more)
        {
            var c = ok ? Green : Red;
            for (int i = 3; i > 0; i--) using (var b = new SolidBrush(Color.FromArgb(28, c))) g.FillEllipse(b, 246 - i * 3, y + 6 - i * 3, 14 + i * 6, 14 + i * 6);
            using (var b = new SolidBrush(c)) g.FillEllipse(b, 246, y + 6, 14, 14);
            Write(g, text, 17, Words, new RectangleF(276, y, 440, 26), true); Write(g, more, 13, Dim, new RectangleF(276, y + 24, 440, 20));
        }
        protected override void OnPaint(PaintEventArgs e) { e.Graphics.ScaleTransform(scale, scale); DrawAll(e.Graphics); }
        void DrawAll(Graphics g)
        {
            g.SmoothingMode = SmoothingMode.AntiAlias; g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit; g.PixelOffsetMode = PixelOffsetMode.HighQuality;
            using (var b = new LinearGradientBrush(new Rectangle(0, -1, 760, 473), Color.FromArgb(16, 8, 28), Color.FromArgb(58, 18, 98), 90f)) g.FillRectangle(b, 0, 0, 760, 470);
            using (var b = new SolidBrush(Color.FromArgb(95, 0, 0, 0))) g.FillRectangle(b, 0, 0, 200, 470);
            Logo(g, 18, 20, 54); Write(g, "HyperViper", 21, Words, new RectangleF(76, 24, 124, 30), true); Write(g, "Steam Launcher", 13, Dim, new RectangleF(77, 50, 120, 20));
            string[] titles = { "Ready to play?", "Bot Link", "Settings" }; Write(g, titles[tab], 27, Words, new RectangleF(226, 26, 500, 40), true);
            if (tab == 0)
            {
                using (var p = Round(new RectangleF(228, 84, 504, 212), 22)) using (var b = new SolidBrush(Color.FromArgb(105, 0, 0, 0))) g.FillPath(b, p);
                Light(g, 104, installer.Game != null, installer.Game != null ? "Gorilla Tag found" : "Gorilla Tag not found", installer.Game != null ? "From your Steam library" : "Choose the folder it is in");
                Light(g, 166, installer.HasBepInEx, installer.HasBepInEx ? "BepInEx is ready" : "BepInEx is missing", installer.HasBepInEx ? "It loads mods into the game" : "HyperViper needs it to load");
                Light(g, 228, installer.UpToDate, installer.UpToDate ? "HyperViper is installed" : installer.Installed ? "HyperViper needs an update" : "HyperViper isn't installed yet", installer.UpToDate ? "Your other mods stay as they are" : "The button below does it for you");
            }
            else if (tab == 1)
            {
                using (var p = Round(new RectangleF(228, 80, 504, 72), 22)) using (var b = new SolidBrush(Color.FromArgb(105, 0, 0, 0))) g.FillPath(b, p);
                bool on = bot != null && bot.On, linked = running && on && bot.Doing.StartsWith("Controlled");
                string now = bot == null ? "Install BepInEx first" : !on ? "The bot is off" : !installer.Installed ? "HyperViper isn't installed yet" : !installer.UpToDate ? "HyperViper needs an update" : !running ? "The game isn't running" : linked ? "Linked to your headset" : bot.Doing == "" ? "Waiting for the menu" : bot.Doing;
                string next = bot == null ? "The Launch page helps you" : !on ? "Switch it on to link your headset" : !installer.UpToDate ? "Use the button on the Launch page" : !running ? "Start it on the Launch page" : linked ? bot.Doing.Replace("Controlled: ", "Doing: ") : "Open the Bot tab on your headset";
                Light(g, 94, linked, now, next);
                Fill(g, new RectangleF(228, 236, 308, 62), 18, Color.FromArgb(8, 4, 14), Color.FromArgb(8, 4, 14));
                string code = bot == null || bot.Code == "" ? "Switch it on" : showCode ? bot.Code : "\u2022\u2022\u2022\u2022";
                Write(g, code, bot == null || bot.Code == "" ? 18 : 31, Words, new RectangleF(228, 236, 308, 62), true, StringAlignment.Center, StringAlignment.Center);
                Write(g, "On your headset, open Bot, press Type Bot Code and type this code. You do that once. Don't share it: whoever has it can move this account.\n\nBoth have to be in the same home, and in the same private or modded lobby.", 14, Dim, new RectangleF(228, 312, 504, 92));
            }
            else
            {
                Write(g, "Game folder", 14, Dim, new RectangleF(228, 84, 400, 20)); Write(g, installer.Game ?? "Not found", 15, Words, new RectangleF(228, 106, 504, 44));
                Write(g, "HyperViper only works in private and modded lobbies, or outside a lobby. Modding can still get an account banned.", 14, Dim, new RectangleF(228, 308, 504, 60));
            }
            foreach (var s in spots)
            {
                var r = new RectangleF(s.At.X, s.At.Y, s.At.Width, s.At.Height);
                var c = s.Main || s.Chosen ? Purple : Color.FromArgb(62, 44, 92); if (!s.Enabled) c = Color.FromArgb(38, 30, 54);
                if (s.Main) for (int i = 4; i > 0; i--) using (var p = Round(RectangleF.Inflate(r, i * 2, i * 2), 26)) using (var b = new SolidBrush(Color.FromArgb((int)(10 + 14 * s.Glow), Purple))) g.FillPath(b, p);
                if (s.Main || s.Chosen || tab > 0 && s.At.X > 200 || s.Glow > 0.01f) Fill(g, r, s.Main ? 24 : 15, Mix(c, Color.White, 0.16f * s.Glow), Mix(c, Color.Black, 0.45f - 0.15f * s.Glow));
                Write(g, s.Text, s.Main ? 25 : 16, s.Enabled ? Words : Color.FromArgb(110, 98, 130), s.At.X < 200 ? new RectangleF(r.X + 16, r.Y, r.Width - 16, r.Height) : r, s.Main || s.Chosen, s.At.X < 200 ? StringAlignment.Near : StringAlignment.Center, StringAlignment.Center);
            }
            if (message != "") Write(g, message, 14, bad ? Red : Dim, new RectangleF(228, 410, 504, 44), false, StringAlignment.Center, StringAlignment.Center);
        }

        // ---- For the build: pictures of the window, and the icon ----
        void Picture(string file, int page)
        {
            if (page == 1) { Look(); bot = new BotSettings(Path.Combine(Path.GetTempPath(), "hyperviper-example")); bot.Switch(true); showCode = true; }
            tab = page; message = ""; Arrange();
            using (var b = new Bitmap(1520, 940)) { using (var g = Graphics.FromImage(b)) { g.ScaleTransform(2, 2); DrawAll(g); } b.Save(file, ImageFormat.Png); }
        }
        [STAThread]
        static void Main(string[] args)
        {
            if (args.Length == 2 && args[0] == "--logo") { using (var b = new Bitmap(256, 256)) { using (var g = Graphics.FromImage(b)) { g.SmoothingMode = SmoothingMode.AntiAlias; Logo(g, 0, 0, 256); } b.Save(args[1], ImageFormat.Png); } return; }
            Application.EnableVisualStyles(); Application.SetCompatibleTextRenderingDefault(false);
            if (args.Length == 2 && args[0] == "--pictures") { using (var l = new Launcher()) for (int i = 0; i < 3; i++) l.Picture(Path.Combine(args[1], "launcher-" + i + ".png"), i); return; }
            Application.Run(new Launcher());
        }
    }
}
