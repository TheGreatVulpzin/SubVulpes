// The Settings page: Server Settings, Launcher Settings and Advanced Settings, with the Save bar and the list of past logs.
using System;
using System.Collections.Generic;

using System.Drawing;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;
using SubVulpes.Ui;

namespace SubVulpes
{
    partial class LauncherForm
    {
        TableLayoutPanel settingsHost;
        Control settingsBarPanel;
        readonly List<Control> subPages = new List<Control>();
        readonly List<TabLabel> subTabs = new List<TabLabel>();

        // Server settings
        TextField nameBox, passwordBox, welcomeBox;
        Dropdown modeBox;
        NumberField playersBox, roundBox, portBox, bytesBox;
        Label dirtyText;
        FlatButton saveButton, undoButton;
        bool loading, dirty;

        // Launcher settings
        TextField folderBox;
        FlatButton browseButton, checkUpdate;
        Switch previewsBox, debugModeBox, autoOfficialBox, voiceBox;

        // Master server and log, on the Server Settings page
        TextField masterBox;
        Switch statusLineBox;
        string ServerIniFile { get { return Path.Combine(folder, "user", "server.ini"); } }
        // off, cryptic, or an address as 1.2.3.4 or 1.2.3.4:27590.
        static readonly Regex MasterValue = new Regex(@"^(off|cryptic|\d{1,3}(\.\d{1,3}){3}(:\d{1,5})?)$", RegexOptions.IgnoreCase);

        // OverRosa settings, on the Server Settings page
        Switch overRosaBox, publicPlayersBox, allowVanillaBox;
        Dropdown turnAwayBox;
        TextField refusalBox, holdingTextBox, motdBox;
        // The rows of Server Info that only OverRosa players see: the row number in mapTable and its height.
        readonly List<KeyValuePair<int, float>> overRosaOnlyRows = new List<KeyValuePair<int, float>>();
        TableLayoutPanel overRosaExtra, mapTable;
        Dropdown mapBox;
        int turnAwayRow = -1, mapRow = -1;
        float turnAwayHeight, mapHeight;
        bool runOverRosa, runShowPlayers, runRequireAll;
        Switch requireAllBox;
        Dropdown themeBox, accentBox;

        // Advanced settings
        Dropdown presetBox;
        Label presetText;
        Switch profileBox, timersBox, packetsBox, freezeBox;
        Segmented dumpType;

        // Past logs
        DataGridView testsList;
        TextField testNotes;

        static readonly Color[][] Accents = {
            new[] { Color.FromArgb(217, 99, 30), Color.FromArgb(240, 138, 75) }, new[] { Color.FromArgb(37, 99, 235), Color.FromArgb(96, 165, 250) },
            new[] { Color.FromArgb(22, 163, 74), Color.FromArgb(74, 222, 128) }, new[] { Color.FromArgb(219, 39, 119), Color.FromArgb(244, 114, 182) },
            new[] { Color.FromArgb(112, 82, 196), Color.FromArgb(176, 158, 240) } };
        static readonly string[] AccentNames = { "Orange", "Blue", "Green", "Pink", "Violet" };

        // ------------------------------------------------------------ the page

        Control SettingsHost()
        {
            var host = new TableLayoutPanel { ColumnCount = 1, RowCount = 3, Dock = DockStyle.Fill };
            settingsHost = host;
            host.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            host.RowStyles.Add(new RowStyle(SizeType.Absolute, 40));
            host.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
            host.RowStyles.Add(new RowStyle(SizeType.Absolute, 58));
            var strip = new RuledPanel { Dock = DockStyle.Fill, Padding = new Padding(16, 0, 16, 0), Tag = "subbar", Margin = new Padding(0) };
            string[] names = { "Server Settings", "Launcher Settings", "Past Logs", "Advanced Settings" };
            settingsBarPanel = SettingsBar();
            var area = new Panel { Dock = DockStyle.Fill, Padding = new Padding(16, 8, 16, 10) };
            Control[] subs = { ServerSettingsPage(), LauncherSettingsPage(), TestsPage(), AdvancedSettingsPage() };
            for (int i = names.Length - 1; i >= 0; i--) {
                var tab = new TabLabel(names[i]) { Selected = i == 0, Sub = true };
                int index = i;
                tab.Click += delegate { ShowSub(index); };
                subTabs.Insert(0, tab);
                strip.Controls.Add(tab);
                subs[i].Dock = DockStyle.Fill;
                subs[i].Visible = i == 0;
                area.Controls.Add(subs[i]);
                subPages.Insert(0, subs[i]);
            }
            host.Controls.Add(strip, 0, 0);
            host.Controls.Add(area, 0, 1);
            host.Controls.Add(settingsBarPanel, 0, 2);
            return host;
        }

        void ShowSub(int index)
        {
            for (int k = 0; k < subPages.Count; k++) {
                subPages[k].Visible = k == index;
                subTabs[k].Selected = k == index;
                subTabs[k].Invalidate();
            }
            // Only the server settings wait for the Save button. The other pages apply each change at once.
            settingsBarPanel.Visible = index == 0;
            settingsHost.RowStyles[2].Height = index == 0 ? 58 : 0;
            if (index == 2) LoadTests();
        }

        void SetDebugMode(bool enabled)
        {
            subTabs[3].Visible = enabled;
            if (!enabled && subPages[3].Visible) ShowSub(1);
        }

        void SetDebug(bool enabled)
        {
            debugModeBox.On = enabled;
            SetDebugMode(enabled);
            settings.Set("developer", enabled ? "1" : "0");
            settings.Save();
        }

        // ------------------------------------------------------------ rows

        static Label L(string text, bool bold, bool muted)
        {
            return new Label { Text = text, AutoSize = true, Font = UI.F(bold ? 10f : 9.5f, bold ? FontStyle.Bold : FontStyle.Regular), Tag = muted ? "muted" : null, Margin = new Padding(0) };
        }

        static TableLayoutPanel RowTable()
        {
            var t = new TableLayoutPanel { Dock = DockStyle.Top, AutoSize = true, ColumnCount = 4 };
            t.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 260));
            t.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 16));
            t.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            t.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 20));
            return t;
        }

        static void Compact(Control c)
        {
            var button = c as FlatButton;
            if (button != null) return;
            foreach (Control k in c.Controls) Compact(k);
        }

        static FlowLayoutPanel Inline(params Control[] items)
        {
            var f = new FlowLayoutPanel { AutoSize = true, WrapContents = false, Margin = new Padding(0) };
            foreach (var c in items) f.Controls.Add(c);
            return f;
        }

        static TextField Field(int width)
        {
            return new TextField(width, false);
        }

        static NumberField Number(int width, decimal minimum, decimal maximum)
        {
            return new NumberField(width) { Minimum = minimum, Maximum = maximum };
        }

        static Dropdown Combo(int width, params object[] items)
        {
            var c = new Dropdown(width);
            c.Items.AddRange(items);
            return c;
        }

        void Section(TableLayoutPanel t, string title)
        {
            int row = t.RowCount++;
            t.RowStyles.Add(new RowStyle(SizeType.Absolute, 44));
            var p = new Panel { Dock = DockStyle.Fill, Margin = new Padding(0) };
            var l = L(title, true, false);
            l.Font = UI.F(11f, FontStyle.Bold);
            l.Location = new Point(0, 14);
            var line = new Panel { Dock = DockStyle.Bottom, Height = 1, Tag = "line" };
            p.Controls.Add(l);
            p.Controls.Add(line);
            t.Controls.Add(p, 0, row);
            t.SetColumnSpan(p, 4);
        }

        // A row of controls with no label. It starts at the left edge, like the labels of the other rows.
        void AddWide(TableLayoutPanel t, Control input)
        {
            int row = t.RowCount++;
            t.RowStyles.Add(new RowStyle(SizeType.Absolute, 48));
            input.Anchor = AnchorStyles.Left;
            input.Margin = new Padding(0);
            t.Controls.Add(input, 0, row);
            t.SetColumnSpan(input, 4);
        }

        // A label with its help line under it, the field, and a badge when the setting needs a restart.
        // The help is plain text and not a hover icon, so that a person finds it without searching for it.
        void AddRow(TableLayoutPanel t, string label, string help, Control input, string badge)
        {
            int row = t.RowCount++;
            t.RowStyles.Add(new RowStyle(SizeType.Absolute, Math.Max(help != null ? 58 : 48, input is TextField ? input.Height + 12 : 0)));
            var lab = new FlowLayoutPanel { FlowDirection = FlowDirection.TopDown, WrapContents = false, AutoSize = true, Anchor = AnchorStyles.Left, Margin = new Padding(0, 4, 0, 0) };
            var title = L(label, false, false);
            lab.Controls.Add(title);
            if (help != null)
            {
                var note = L(help, false, false);
                note.Tag = "hint";
                note.Font = UI.F(8.5f, FontStyle.Regular);
                note.MaximumSize = new Size(250, 0);
                note.Margin = new Padding(0, 1, 0, 0);
                lab.Controls.Add(note);
            }
            t.Controls.Add(lab, 0, row);
            input.Anchor = AnchorStyles.Left;
            input.Margin = new Padding(0);
            input.AccessibleName = label;
            var field = input as TextField;
            if (field != null) field.Box.AccessibleName = label;
            Compact(input);
            Control cell = input;
            if (badge != null) {
                // The badge shows only when the server runs with another value than the field.
                var mark = new Badge(badge) { Margin = new Padding(12, 2, 0, 0), Visible = false };
                restartBadges[label] = mark;
                cell = Inline(input, mark);
            }
            cell.Anchor = AnchorStyles.Left;
            t.Controls.Add(cell, 2, row);
        }

        static Control ScrollPage(Action<TableLayoutPanel> build)
        {
            var scroll = new Panel { Dock = DockStyle.Fill, AutoScroll = true };
            var t = RowTable();
            build(t);
            scroll.Controls.Add(t);
            return scroll;
        }

        // ------------------------------------------------------------ server settings

        Control ServerSettingsPage()
        {
            nameBox = Field(300);
            nameBox.Box.MaxLength = 49;
            passwordBox = Field(220);
            passwordBox.Box.MaxLength = 49;
            passwordBox.Box.UseSystemPasswordChar = true;
            var show = new FlatButton("Show") { Margin = new Padding(8, 0, 0, 0) };
            show.Click += delegate
            {
                passwordBox.Box.UseSystemPasswordChar = !passwordBox.Box.UseSystemPasswordChar;
                show.Text = passwordBox.Box.UseSystemPasswordChar ? "Show" : "Hide";
                show.Invalidate();
            };
            welcomeBox = new TextField(380, true);
            modeBox = Combo(160);
            playersBox = Number(80, 2, 128);
            roundBox = Number(80, 1, 30);
            portBox = Number(100, 1, 65535);
            bytesBox = Number(120, 0, 100000000);
            voiceBox = new Switch { AccessibleName = "Voice chat" };
            modeBox.SelectedIndexChanged += delegate { var m = modeBox.SelectedItem as Mode; roundBox.Enabled = m != null && m.Value == "3"; };
            motdBox = Field(560);
            motdBox.Box.MaxLength = MotdMaxLength;
            motdBox.TextChanged += delegate { if (!loading) SetDirty(true); };
            return ScrollPage(delegate (TableLayoutPanel t)
            {
                Section(t, "Server Info");
                // The message and the image are for OverRosa players: they show only with OverRosa compatibility on.
                // They stand outside the OverRosa section, with the other facts about the server.
                mapTable = t;
                // The name and the image say who the server is. The two messages follow. The password comes last.
                AddRow(t, "Server Name", null, nameBox, null);
                int imageRow = t.RowCount;
                AddRow(t, "Server Image", null, ServerImageControl(), null);
                t.RowStyles[imageRow].Height = 84;
                overRosaOnlyRows.Add(new KeyValuePair<int, float>(imageRow, 84));
                int motdRow = t.RowCount;
                AddRow(t, "MOTD Message", "Shown to players when they join the server with the OverRosa client.", motdBox, null);
                overRosaOnlyRows.Add(new KeyValuePair<int, float>(motdRow, t.RowStyles[motdRow].Height));
                AddRow(t, "Newspaper MOTD", "Shown to players in the in-game newspaper (readme.txt).", welcomeBox, null);
                AddRow(t, "Admin Password", "In the game, type /admin and this password.", Inline(passwordBox, show), null);
                Section(t, "Network");
                AddRow(t, "Port", "Forward this UDP port on your router. The default is 27584.", portBox, "Restart required");
                AddRow(t, "Upload Limit", "Shared by all players, in bytes per second.", bytesBox, null);
                Section(t, "Game");
                AddRow(t, "Game Mode", null, modeBox, "Restart required");
                mapBox = Combo(240);
                mapBox.SelectedIndexChanged += delegate { if (!loading) SetDirty(true); };
                mapTable = t;
                mapRow = t.RowCount;
                AddRow(t, "Map", null, mapBox, null);
                mapHeight = t.RowStyles[mapRow].Height;
                AddRow(t, "Max Players", null, playersBox, "Restart required");
                AddRow(t, "Round Time", "Minutes in Round mode.", roundBox, null);
                AddRow(t, "Voice Chat", null, voiceBox, "Restart required");
                Section(t, "Server List and Log");
                masterBox = new TextField(240, false);
                masterBox.Box.MaxLength = 40;
                masterBox.TextChanged += delegate { if (!loading) SetDirty(true); };
                AddRow(t, "Master Server", "off, cryptic or an address like 1.2.3.4:27590. Applies at the next start.", masterBox, null);
                statusLineBox = new Switch { AccessibleName = "Status Line in the Log" };
                statusLineBox.Changed += delegate { if (!loading) SetDirty(true); };
                AddRow(t, "Status Line in the Log", "A line with the tick rate and the players each minute. Applies at the next start.", statusLineBox, null);
                Section(t, "OverRosa");
                overRosaBox = new Switch { AccessibleName = "OverRosa Compatibility" };
                overRosaBox.Changed += delegate { OverRosaChanged(); };
                AddRow(t, "OverRosa Compatibility", null, overRosaBox, "Restart required");
                // The rest of the section shows only when the mode is on.
                overRosaExtra = new TableLayoutPanel { AutoSize = true, Dock = DockStyle.Top, ColumnCount = 4, Visible = false, Margin = new Padding(0) };
                overRosaExtra.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 260));
                overRosaExtra.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 16));
                overRosaExtra.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
                overRosaExtra.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 20));
                publicPlayersBox = new Switch { AccessibleName = "Show the Player List Publicly" };
                publicPlayersBox.Changed += delegate { if (!loading) { SetDirty(true); UpdateRestartBadges(); } };
                AddRow(overRosaExtra, "Show the Player List Publicly", null, publicPlayersBox, "Restart required");
                requireAllBox = new Switch { AccessibleName = "Require All Mods" };
                requireAllBox.Changed += delegate { if (!loading) { SetDirty(true); UpdateRestartBadges(); } };
                AddRow(overRosaExtra, "Require All Mods", null, requireAllBox, "Restart required");
                allowVanillaBox = new Switch { AccessibleName = "Allow Vanilla Clients" };
                allowVanillaBox.Changed += delegate { if (!loading) { UpdatePolicyRows(); SetDirty(true); } };
                turnAwayBox = Combo(180, "Refuse", "Holding Game");
                turnAwayBox.SelectedIndex = 1;
                turnAwayBox.SelectedIndexChanged += delegate { if (!loading) { UpdatePolicyRows(); SetDirty(true); } };
                AddRow(overRosaExtra, "Allow Vanilla Clients", null, allowVanillaBox, null);
                turnAwayRow = overRosaExtra.RowCount;
                AddRow(overRosaExtra, "If Not Allowed", null, turnAwayBox, null);
                turnAwayHeight = overRosaExtra.RowStyles[turnAwayRow].Height;
                holdingTextBox = new TextField(560, true);
                holdingTextBox.Height = 76;
                holdingTextBox.Box.MaxLength = 256;
                holdingTextBox.TextChanged += delegate { if (!loading) SetDirty(true); };
                AddRow(overRosaExtra, "Holding Game Text", null, holdingTextBox, null);
                refusalBox = new TextField(560, true);
                refusalBox.Height = 60;
                refusalBox.Box.MaxLength = 128;
                refusalBox.TextChanged += delegate { if (!loading) SetDirty(true); };
                AddRow(overRosaExtra, "Refusal Text", null, refusalBox, null);
                int extraRow = t.RowCount++;
                t.RowStyles.Add(new RowStyle(SizeType.AutoSize));
                t.Controls.Add(overRosaExtra, 0, extraRow);
                t.SetColumnSpan(overRosaExtra, 4);
                WatchSettings();
            });
        }

        // The switch shows the rest of the section at once. The files, the tab and the table wait for Save.
        void OverRosaChanged()
        {
            if (loading) return;
            if (overRosaBox.On) LoadMapChoices();
            UpdateOverRosaRows();
            SetDirty(true);
            UpdateRestartBadges();
        }

        // Shows or hides the rows that only OverRosa players see. A hidden row has no height and its controls are hidden.
        void ShowOverRosaOnlyRows(bool on)
        {
            if (mapTable == null) return;
            foreach (var row in overRosaOnlyRows) {
                mapTable.RowStyles[row.Key].Height = on ? row.Value : 0;
                foreach (int column in new[] { 0, 2 }) {
                    Control c = mapTable.GetControlFromPosition(column, row.Key);
                    if (c != null) c.Visible = on;
                }
            }
            mapTable.PerformLayout();
        }

        // ------------------------------------------------------------ message and image of the server

        // The message of the day and the image of the server are two files that the server reads while it runs.
        // They are overrosa/motd.txt (plain text, up to 256 bytes) and overrosa/icon.png (a PNG up to 256 KB).
        const int MotdMaxLength = 250;
        const long ServerImageMaxBytes = 256 * 1024;
        string MotdFile { get { return Path.Combine(folder, "overrosa", "motd.txt"); } }
        string ServerImageFile { get { return Path.Combine(folder, "overrosa", "icon.png"); } }

        PictureBox imageView;
        Label imageNote;
        Image imageShown;
        // A file that the owner chose and that Save copies. A removal that Save carries out.
        string imageChosen;
        bool imageRemoved;
        // The text that the box showed after the load. Save writes the file only when the text changed.
        string motdLoaded = "";

        Control ServerImageControl()
        {
            imageView = new PictureBox { Width = 64, Height = 64, SizeMode = PictureBoxSizeMode.Zoom, BorderStyle = BorderStyle.FixedSingle,
                Margin = new Padding(0, 0, 14, 0), AccessibleName = "Server image preview" };
            imageNote = L("No image", false, true);
            imageNote.Margin = new Padding(0, 8, 0, 0);
            var choose = new FlatButton("Choose…");
            var remove = new FlatButton("Remove") { Margin = new Padding(8, 0, 0, 0) };
            choose.Click += delegate { ChooseServerImage(); };
            remove.Click += delegate {
                imageChosen = null;
                imageRemoved = true;
                ShowServerImage(null, "No image");
                SetDirty(true);
            };
            var side = new FlowLayoutPanel { FlowDirection = FlowDirection.TopDown, WrapContents = false, AutoSize = true, Margin = new Padding(0) };
            side.Controls.Add(Inline(choose, remove));
            side.Controls.Add(imageNote);
            return Inline(imageView, side);
        }

        void ShowServerImage(Image picture, string note)
        {
            if (imageView == null) return;
            imageView.Image = picture;
            if (imageShown != null) imageShown.Dispose();
            imageShown = picture;
            imageNote.Text = note;
        }

        // A PNG that the server accepts: the signature of a PNG and at most 256 KB. Returns the problem, or null.
        static string ServerImageProblem(string file)
        {
            try {
                var info = new FileInfo(file);
                if (!info.Exists) return "The file does not exist.";
                if (info.Length > ServerImageMaxBytes) return "The image is above 256 KB.";
                var head = new byte[8];
                using (var stream = File.OpenRead(file)) if (stream.Read(head, 0, 8) != 8) return "The file is not a PNG.";
                byte[] signature = { 0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A };
                for (int i = 0; i < 8; i++) if (head[i] != signature[i]) return "The file is not a PNG.";
                return null;
            } catch (Exception ex) { return ex.Message; }
        }

        void ChooseServerImage()
        {
            string file;
            using (var dialog = new OpenFileDialog { Filter = "PNG image (*.png)|*.png", Title = "Choose the image of the server" }) {
                if (dialog.ShowDialog(this) != DialogResult.OK) return;
                file = dialog.FileName;
            }
            string problem = ServerImageProblem(file);
            if (problem != null) { message.Text = "Cannot use the image: " + problem; return; }
            Image picture = LoadPicture(file, ServerImageMaxBytes);
            if (picture == null) { message.Text = "Cannot use the image: the file is not a readable PNG."; return; }
            imageChosen = file;
            imageRemoved = false;
            ShowServerImage(picture, Path.GetFileName(file) + ", " + FormatBytes(new FileInfo(file).Length));
            SetDirty(true);
        }

        // Reads the files again: the box and the picture show what is on the disk.
        void LoadServerInfo()
        {
            imageChosen = null;
            imageRemoved = false;
            string motd = "";
            try {
                if (File.Exists(MotdFile) && new FileInfo(MotdFile).Length <= 4096)
                    motd = Encoding.UTF8.GetString(File.ReadAllBytes(MotdFile)).Replace("\r\n", " ").Replace('\n', ' ').Replace('\r', ' ').Trim();
            } catch (Exception) { motd = ""; }
            if (motd.Length > MotdMaxLength) motd = motd.Substring(0, MotdMaxLength);
            motdLoaded = motd;
            motdBox.Text = motd;
            Image picture = null;
            string note = "No image";
            try {
                if (File.Exists(ServerImageFile)) {
                    picture = ServerImageProblem(ServerImageFile) == null ? LoadPicture(ServerImageFile, ServerImageMaxBytes) : null;
                    note = picture != null ? "icon.png, " + FormatBytes(new FileInfo(ServerImageFile).Length) : "The image is not a PNG of 256 KB or less";
                }
            } catch (Exception) { picture = null; }
            ShowServerImage(picture, note);
        }

        // Writes the message and the image. A text that did not change leaves its file as it is.
        void SaveServerInfo()
        {
            string motd = motdBox.Text.Trim();
            if (motd != motdLoaded) {
                if (motd.Length == 0) { if (File.Exists(MotdFile)) File.Delete(MotdFile); }
                else {
                    Directory.CreateDirectory(Path.GetDirectoryName(MotdFile));
                    File.WriteAllBytes(MotdFile, new UTF8Encoding(false).GetBytes(motd));
                }
                motdLoaded = motd;
            }
            if (imageChosen != null) {
                string problem = ServerImageProblem(imageChosen);
                if (problem != null) throw new IOException("The image of the server: " + problem);
                Directory.CreateDirectory(Path.GetDirectoryName(ServerImageFile));
                File.Copy(imageChosen, ServerImageFile, true);
            } else if (imageRemoved && File.Exists(ServerImageFile)) File.Delete(ServerImageFile);
            imageChosen = null;
            imageRemoved = false;
        }

        void UpdateOverRosaRows()
        {
            ShowOverRosaOnlyRows(overRosaBox.On);
            if (overRosaExtra != null) overRosaExtra.Visible = overRosaBox.On;
            if (mapTable != null && mapRow >= 0) {
                mapTable.RowStyles[mapRow].Height = overRosaBox.On ? mapHeight : 0;
                if (mapBox != null) mapBox.Visible = overRosaBox.On;
                mapTable.PerformLayout();
            }
            UpdatePolicyRows();
        }

        // The tab and the plugin table follow the saved mode: the mods of the server join the list.
        void ApplyOverRosaMode()
        {
            bool on = overRosaBox != null && overRosaBox.On;
            if (tabLabels.ContainsKey("Plugins")) tabLabels["Plugins"].SetText(on ? "Plugins & Mods" : "Plugins");
            if (pluginSubTabs.Count > 0) pluginSubTabs[0].SetText(on ? "My Plugins & Mods" : "My Plugins");
            if (overRosaExtra != null) overRosaExtra.Visible = on;
            ShowOverRosaOnlyRows(on);
            if (mapTable != null && mapRow >= 0) {
                mapTable.RowStyles[mapRow].Height = on ? mapHeight : 0;
                if (mapBox != null) mapBox.Visible = on;
                mapTable.PerformLayout();
            }
            if (installButton != null) { installButton.Text = InstallLabel(); installButton.Glyph = "download"; }
            // The kind filter of the Workshop exists with mods in the catalog.
            ApplyCatalogType(on);
            // The kind filter exists only with mods in the table. Without OverRosa the table shows plugins alone.
            if (pluginKind != null) {
                pluginKind.Visible = on;
                if (!on && kindFilter != 0) { kindFilter = 0; pluginKind.SelectedIndex = 0; }
            }
            if (pluginGrid != null) RebuildPlugins();
        }

        // The turn-away choice shows only when vanilla clients are not allowed. The holding text stays
        // visible, so that the owner can change it when the map or a required mod changes.
        void UpdatePolicyRows()
        {
            if (overRosaExtra == null || turnAwayRow < 0) return;
            bool show = !allowVanillaBox.On;
            overRosaExtra.RowStyles[turnAwayRow].Height = show ? turnAwayHeight : 0;
            turnAwayBox.Visible = show;
            overRosaExtra.PerformLayout();
        }

        // An empty or wrong text means off. The server also warns about a wrong value, so a hand edit stays safe.
        void SaveMasterServer()
        {
            string text = masterBox.Text.Trim();
            if (text.Length == 0 || !MasterValue.IsMatch(text)) {
                if (text.Length > 0) message.Text = "Master Server must be off, cryptic or an address like 1.2.3.4:27590. It is saved as off.";
                text = "off";
                masterBox.Text = text;
            }
            Directory.CreateDirectory(Path.GetDirectoryName(ServerIniFile));
            var file = new KeyFile(ServerIniFile);
            file.Set("master_server", text.ToLowerInvariant());
            file.Save();
        }

        // Save writes both files. The option needs a restart; host.ini applies while the server runs.
        void SaveOverRosaFiles()
        {
            Directory.CreateDirectory(Path.GetDirectoryName(OverRosaOptionFile));
            var option = new KeyFile(OverRosaOptionFile);
            option.Set("overrosa_compat", overRosaBox.On ? "1" : "0");
            option.Set("show_players", publicPlayersBox.On ? "1" : "0");
            option.Save();
            Directory.CreateDirectory(Path.GetDirectoryName(OverRosaPolicyFile));
            var policy = new KeyFile(OverRosaPolicyFile);
            policy.Set("vanilla", allowVanillaBox.On ? "accept" : "refuse");
            policy.Set("holding", turnAwayBox.SelectedIndex == 1 ? "1" : "0");
            string holdingText = holdingTextBox.Text.Trim();
            policy.Set("holding_text", holdingText.Length == 0 ? OverRosaDefaultHoldingText : holdingText);
            string refusal = refusalBox.Text.Trim();
            policy.Set("refusal", refusal.Length == 0 ? "This server does not take this client." : refusal);
            policy.Save();
            // The server reads overrosa/mods.ini when it starts.
            WriteRequireAll(requireAllBox.On);
            SaveServerInfo();
        }

        readonly Dictionary<string, Badge> restartBadges = new Dictionary<string, Badge>();
        string[] runValues;   // port, game mode and max players that the running server started with

        string[] CurrentRestartValues()
        {
            var mode = modeBox.SelectedItem as Mode;
            return new[] { portBox.Value.ToString(CultureInfo.InvariantCulture), mode == null ? "" : mode.Value, playersBox.Value.ToString(CultureInfo.InvariantCulture), voiceBox.On ? "1" : "0" };
        }

        void UpdateRestartBadges()
        {
            if (portBox == null || modeBox == null || playersBox == null || voiceBox == null) return;
            string[] now = CurrentRestartValues();
            string[] labels = { "Port", "Game Mode", "Max Players", "Voice Chat" };
            for (int i = 0; i < labels.Length; i++) {
                Badge badge;
                if (restartBadges.TryGetValue(labels[i], out badge)) badge.Visible = server != null && runValues != null && runValues[i] != now[i];
            }
            Badge extra;
            if (overRosaBox != null && restartBadges.TryGetValue("OverRosa Compatibility", out extra))
                extra.Visible = server != null && runOverRosa != overRosaBox.On;
            if (publicPlayersBox != null && restartBadges.TryGetValue("Show the Player List Publicly", out extra))
                extra.Visible = server != null && runShowPlayers != publicPlayersBox.On;
            if (requireAllBox != null && restartBadges.TryGetValue("Require All Mods", out extra))
                extra.Visible = server != null && runRequireAll != requireAllBox.On;
        }

        void WatchSettings()
        {
            EventHandler changed = delegate { SetDirty(true); UpdateRestartBadges(); };
            foreach (TextField f in new[] { nameBox, passwordBox, welcomeBox, playersBox, roundBox, portBox, bytesBox }) f.TextChanged += changed;
            modeBox.SelectedIndexChanged += changed;
            voiceBox.Changed += changed;
        }

        // One bar for the server settings. Reset to defaults sits apart on the left, because it is a last resort.
        Control SettingsBar()
        {
            var bar = new Panel { Dock = DockStyle.Fill, Padding = new Padding(0, 8, 16, 8) };
            var line = new Panel { Dock = DockStyle.Top, Height = 1, Tag = "line" };
            var reset = new FlatButton("Reset to defaults…") { Kind = "link", Dock = DockStyle.Left };
            reset.Click += delegate { ResetSettings(); };
            // The bar is 58 px high with a line of 1 px at the top and 8 px of padding. A top padding of 3 puts the buttons at the middle.
            var flow = new FlowLayoutPanel { Dock = DockStyle.Right, AutoSize = true, WrapContents = false, FlowDirection = FlowDirection.RightToLeft, Padding = new Padding(0, 3, 0, 0) };
            saveButton = new FlatButton("Save") { Kind = "primary", Enabled = false, Margin = new Padding(8, 0, 0, 0) };
            undoButton = new FlatButton("Revert changes") { Enabled = false, Margin = new Padding(8, 0, 0, 0) };
            dirtyText = L("", false, true);
            dirtyText.Margin = new Padding(0, 8, 16, 0);
            saveButton.Click += delegate { SaveSettings(); };
            undoButton.Click += delegate { config.Load(); LoadSettings(); };
            flow.Controls.Add(saveButton);
            flow.Controls.Add(undoButton);
            flow.Controls.Add(dirtyText);
            bar.Controls.Add(flow);
            bar.Controls.Add(reset);
            bar.Controls.Add(line);
            return bar;
        }

        void ResetSettings()
        {
            if (MessageBox.Show(this, "Set the port, the upload limit, the game mode, the player limit, the round time and the voice chat back to their default values?",
                "Reset to defaults", MessageBoxButtons.YesNo, MessageBoxIcon.Warning) != DialogResult.Yes) return;
            portBox.Value = 27584;
            bytesBox.Value = 100000;
            playersBox.Value = 16;
            roundBox.Value = 7;
            foreach (Mode m in modeBox.Items) if (m.Value == "3") modeBox.SelectedItem = m;
            voiceBox.On = true;
            SetDirty(true);
        }

        static decimal Clamp(string text, decimal fallback, NumberField box)
        {
            decimal v;
            if (!decimal.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out v)) v = fallback;
            return Math.Max(box.Minimum, Math.Min(box.Maximum, Math.Round(v)));
        }

        // The map choices: the map of the game, or one mod that brings map files.
        internal sealed class MapChoice
        {
            public string Name = "";
            public OverRosaMod Mod;
            public override string ToString() { return Name; }
        }

        // The map list comes from the mods folder. The enabled map mod is the chosen one.
        void LoadMapChoices()
        {
            if (mapBox == null) return;
            bool wasLoading = loading;
            loading = true;
            ReadOverRosaMods();
            mapBox.Items.Clear();
            mapBox.Items.Add(new MapChoice { Name = "Default" });
            foreach (var m in overRosaMods.Where(m => m.Map).OrderBy(m => m.Name, StringComparer.OrdinalIgnoreCase))
                mapBox.Items.Add(new MapChoice { Name = m.Name + (ModWillBeOn(m) ? "" : " (off)"), Mod = m });
            var active = overRosaMods.FirstOrDefault(m => ModWillBeOn(m) && m.Map);
            int index = 0;
            if (active != null)
                for (int i = 1; i < mapBox.Items.Count; i++)
                    if (((MapChoice)mapBox.Items[i]).Mod.Folder == active.Folder) index = i;
            mapBox.SelectedIndex = index;
            loading = wasLoading;
        }

        // The chosen map is the enabled map mod; the other map mods move to overrosa/disabled.
        void ApplyMapChoice()
        {
            if (mapBox == null || !overRosaBox.On) return;
            var choice = mapBox.SelectedItem as MapChoice;
            ReadOverRosaMods();
            foreach (var m in overRosaMods.Where(m => m.Map).ToList()) {
                bool want = choice != null && choice.Mod != null &&
                            string.Equals(choice.Mod.Folder, m.Folder, StringComparison.OrdinalIgnoreCase);
                if (want != ModWillBeOn(m)) RequestModChange(m, want ? "on" : "off");
            }
            ReadOverRosaMods();
        }

        void LoadSettings()
        {
            loading = true;
            nameBox.Text = config.Get("servername", "");
            passwordBox.Text = config.Get("serverpassword", "");
            if (MissingAdminPassword(passwordBox.Text)) {
                passwordBox.Text = NewAdminPassword();
                config.Set("serverpassword", passwordBox.Text);
                config.Save();
            }
            // A server without the key gets voice chat on, like the admin password above. The game itself starts with it off.
            if (config.Get("voicechat", "") == "") {
                config.Set("voicechat", "1");
                config.Save();
            }
            string readme = Path.Combine(folder, "readme.txt");
            welcomeBox.Text = File.Exists(readme) ? File.ReadAllText(readme, Encoding.Default).TrimEnd() : "";

            string type = config.Get("gametype", "3");
            modeBox.Items.Clear();
            modeBox.Items.Add(new Mode("3", "Round"));
            modeBox.Items.Add(new Mode("4", "World"));
            if (type != "3" && type != "4")
                modeBox.Items.Add(new Mode(type, "Gamemode " + type));
            modeBox.SelectedIndex = -1;
            foreach (Mode m in modeBox.Items)
                if (m.Value == type)
                    modeBox.SelectedItem = m;

            playersBox.Value = Clamp(config.Get("maxnumofplayers", "16"), 16, playersBox);
            roundBox.Value = Clamp(config.Get("roundtime", "7"), 7, roundBox);
            portBox.Value = Clamp(config.Get("port", "27584"), 27584, portBox);
            bytesBox.Value = Clamp(config.Get("servermaxbytespersecond", "100000"), 100000, bytesBox);
            voiceBox.On = config.Get("voicechat", "1") == "1";
            masterBox.Text = new KeyFile(ServerIniFile).Get("master_server", "off");
            statusLineBox.On = settings.Get("status_line", "0") == "1";
            overRosaMode = ReadOverRosaOption("overrosa_compat");
            overRosaBox.On = overRosaMode;
            publicPlayersBox.On = ReadOverRosaOption("show_players");
            requireAllBox.On = ReadRequireAll();
            var policy = new KeyFile(OverRosaPolicyFile);
            allowVanillaBox.On = policy.Get("vanilla", "accept") != "refuse";
            turnAwayBox.SelectedIndex = policy.Get("holding", "1") == "0" ? 0 : 1;
            holdingTextBox.Text = policy.Get("holding_text", OverRosaDefaultHoldingText);
            string refusal = policy.Get("refusal", "This server does not take this client.");
            refusalBox.Text = refusal.Length == 0 ? "This server does not take this client." : refusal;
            LoadMapChoices();
            LoadServerInfo();
            loading = false;
            UpdateOverRosaRows();
            ApplyOverRosaMode();
            SetDirty(false);
            UpdateRestartBadges();
        }

        void SaveSettings()
        {
            // Only the server keys change. The client keys stay as they are. The key voicechat is a server key: the game sends no voice without it.
            config.Set("servername", nameBox.Text);
            config.Set("serverpassword", passwordBox.Text);
            config.Set("gametype", ((Mode)modeBox.SelectedItem).Value);
            config.Set("maxnumofplayers", playersBox.Value.ToString(CultureInfo.InvariantCulture));
            config.Set("roundtime", roundBox.Value.ToString(CultureInfo.InvariantCulture));
            config.Set("port", portBox.Value.ToString(CultureInfo.InvariantCulture));
            config.Set("servermaxbytespersecond", bytesBox.Value.ToString(CultureInfo.InvariantCulture));
            config.Set("voicechat", voiceBox.On ? "1" : "0");
            config.Save();
            File.WriteAllText(Path.Combine(folder, "readme.txt"), welcomeBox.Text, Encoding.Default);
            settings.Set("status_line", statusLineBox.On ? "1" : "0");
            settings.Save();
            try {
                SaveMasterServer();
                SaveOverRosaFiles();
                ApplyMapChoice();
                overRosaMode = overRosaBox.On;
                ApplyOverRosaMode();
            } catch (Exception ex) {
                message.Text = "Cannot write the OverRosa files: " + ex.Message;
            }
            SetDirty(false);
            dirtyText.Text = server == null ? "Saved ✓" : "Saved ✓ Restart the server to apply them.";
            dirtyText.ForeColor = UI.T.Ok;
            ShowServerName();
            if (stats != null) stats.Set("Port", portBox.Value.ToString(CultureInfo.InvariantCulture));
        }

        void SetDirty(bool value)
        {
            if (loading)
                return;
            dirty = value;
            saveButton.Enabled = value;
            undoButton.Enabled = value;
            saveButton.Invalidate();
            undoButton.Invalidate();
            tabLabels[SettingsPageName].SetText(value ? SettingsPageName + " *" : SettingsPageName);
            dirtyText.Text = value ? "Unsaved changes" : "";
            dirtyText.ForeColor = UI.T.Warn;
        }

        // ------------------------------------------------------------ launcher settings

        Control LauncherSettingsPage()
        {
            folderBox = Field(240);
            folderBox.Box.ReadOnly = true;
            folderBox.Text = folder;
            browseButton = new FlatButton("Browse…") { Margin = new Padding(8, 0, 0, 0) };
            browseButton.Click += delegate { ChooseFolder(); };
            var open = new FlatButton("Open Folder") { Margin = new Padding(8, 0, 0, 0) };
            open.Click += delegate { System.Diagnostics.Process.Start("explorer.exe", "\"" + folder + "\""); };
            checkUpdate = new FlatButton("Check for Updates");
            checkUpdate.Click += async delegate { await CheckForUpdates(); };
            var update = new FlatButton("Update from .ZIP") { Margin = new Padding(0) };
            update.Click += async delegate { await ChooseUpdate(); };
            previewsBox = new Switch { On = settings.Get("pre_releases", "0") == "1", AccessibleName = "Include Beta Versions" };
            previewsBox.Changed += delegate { settings.Set("pre_releases", previewsBox.On ? "1" : "0"); settings.Save(); UpdateBadge(); };
            autoOfficialBox = new Switch { On = settings.Get("auto_official", "1") == "1", AccessibleName = "Autoupdate Standard Official Plugins" };
            autoOfficialBox.Changed += delegate { settings.Set("auto_official", autoOfficialBox.On ? "1" : "0"); settings.Save(); };
            themeBox = Combo(160, "Light", "Dark");
            accentBox = Combo(160, AccentNames);
            themeBox.SelectedIndex = settings.Get("theme", "light") == "dark" ? 1 : 0;
            int accent = 0;
            int.TryParse(settings.Get("accent", "0"), out accent);
            accentBox.SelectedIndex = Math.Max(0, Math.Min(accent, AccentNames.Length - 1));
            EventHandler look = delegate
            {
                settings.Set("theme", themeBox.SelectedIndex == 1 ? "dark" : "light");
                settings.Set("accent", accentBox.SelectedIndex.ToString());
                settings.Save();
                ApplyLook();
            };
            themeBox.SelectedIndexChanged += look;
            accentBox.SelectedIndexChanged += look;
            debugModeBox = new Switch { On = settings.Get("developer", "0") == "1", AccessibleName = "Debug Mode" };
            debugModeBox.Changed += delegate { SetDebug(debugModeBox.On); };
            // The switch lasts for this launcher session only. It is never saved.
            nativeBypass = new Switch { AccessibleName = "Allow unapproved DLLs temporarily" };
            nativeBypass.Changed += delegate
            {
                if (nativeBypass.On && MessageBox.Show(this,
                    "Danger!!! This will skip the content approval process. A DLL plugin has full access to the server and your system. Only use this for plugins that you trust completely.\r\n\r\n" +
                    "Are you sure you want to allow unapproved DLL plugins for this launcher session?",
                    "NATIVE PLUGIN BYPASS", MessageBoxButtons.YesNo, MessageBoxIcon.Warning) != DialogResult.Yes)
                    nativeBypass.On = false;
            };
            UI.Tips.SetToolTip(nativeBypass, "Skips the content approval for this launcher session. Use it only for plugins that you trust.");
            return ScrollPage(delegate (TableLayoutPanel t)
            {
                Section(t, "Server");
                AddRow(t, "Server Folder", null, Inline(folderBox, browseButton, open), null);
                // From the choices a person makes most often to the ones they rarely need. Debug stands last.
                Section(t, "Appearance");
                AddRow(t, "Theme", null, themeBox, null);
                AddRow(t, "Accent Color", null, accentBox, null);
                Section(t, "Version and Updates");
                // The version, then the two ways to update in one row, then the beta switch that the check uses.
                checkUpdate.Margin = new Padding(0, 0, 8, 0);
                AddRow(t, "Version", null, L(AboutVersion(), false, false), null);
                AddRow(t, "Updates", null, Inline(checkUpdate, update), null);
                AddRow(t, "Autoupdate Standard Official Plugins", null, autoOfficialBox, null);
                AddRow(t, "Include Beta Versions", null, previewsBox, null);
                Section(t, "Plugins");
                AddRow(t, "Allow Unapproved DLLs Temporarily", null, nativeBypass, null);
                Section(t, "Debug");
                AddRow(t, "Debug Mode", "Shows the Advanced Settings tab.", debugModeBox, null);
            });
        }

        // Applies the saved theme and accent color to the whole window.
        void ApplyLook()
        {
            int accent = Math.Max(0, Math.Min(accentBox.SelectedIndex, Accents.Length - 1));
            Theme.Light.SetAccent(Accents[accent][0]);
            Theme.Dark.SetAccent(Accents[accent][1]);
            Skin.Window(this, themeBox.SelectedIndex == 1 ? Theme.Dark : Theme.Light);
            tabBar.BackColor = UI.T.Bar;
            statusBar.BackColor = UI.T.SubBar;
            message.ForeColor = UI.T.Muted;
            foreach (Control k in statusBar.Controls) if ((k.Tag as string) == "line") k.BackColor = UI.T.Line;
            RenderConsole();
            RenderPluginDetail();
            RenderCatalog();
            RenderHelp();
            if (!Visible) return;
            // A change of the window size makes the title bar follow the theme.
            Size = new Size(Width + 1, Height);
            Size = new Size(Width - 1, Height);
            Invalidate(true);
        }

        // ------------------------------------------------------------ past logs

        Control TestsPage()
        {
            var page = new TableLayoutPanel { ColumnCount = 1, RowCount = 3 };
            page.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            page.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
            page.RowStyles.Add(new RowStyle(SizeType.Absolute, 80));
            page.RowStyles.Add(new RowStyle(SizeType.Absolute, 40));

            testsList = Table();
            foreach (var c in new[] { "Start", "Preset", "Minutes", "Speed (min/avg)", "Players", "Result", "Size" }) testsList.Columns.Add(c, c);
            testsList.SelectionChanged += delegate { ShowTestNotes(); };
            page.Controls.Add(testsList, 0, 0);

            testNotes = new TextField(200, true) { Dock = DockStyle.Fill, Margin = new Padding(0, 8, 0, 8) };
            UI.Tips.SetToolTip(testNotes, "Notes of the selected log.");
            page.Controls.Add(testNotes, 0, 1);
            var bar = new FlowLayoutPanel { Dock = DockStyle.Fill, WrapContents = false };
            var read = new FlatButton("Read Log") { };
            var delete = new FlatButton("Delete") { Kind = "danger" };
            var pack = new FlatButton("Pack the Selected Log") { };
            var open = new FlatButton("Open Folder") { };
            var save = new FlatButton("Save Notes") { Margin = new Padding(0) };
            pack.Click += delegate { string d = SelectedTest(); if (d != null) { SaveNotes(d, testNotes.Text); PackTest(d); } };
            open.Click += delegate { string d = SelectedTest(); if (d != null) System.Diagnostics.Process.Start("explorer.exe", "\"" + d + "\""); };
            save.Click += delegate { string d = SelectedTest(); if (d != null) SaveNotes(d, testNotes.Text); };
            read.Click += delegate { ReadTestLog(SelectedTest()); };
            delete.Click += delegate { DeleteTest(SelectedTest()); };
            bar.Controls.AddRange(new Control[] { read, pack, open, save, delete });
            page.Controls.Add(bar, 0, 2);
            return page;
        }

        // A table in the style of the launcher: no border, a line between the rows, and a gray header.
        static DataGridView Table()
        {
            var grid = new DataGridView {
                Dock = DockStyle.Fill, ReadOnly = true, AllowUserToAddRows = false, RowHeadersVisible = false, MultiSelect = false,
                SelectionMode = DataGridViewSelectionMode.FullRowSelect, BorderStyle = BorderStyle.None, CellBorderStyle = DataGridViewCellBorderStyle.SingleHorizontal,
                EnableHeadersVisualStyles = false, ColumnHeadersBorderStyle = DataGridViewHeaderBorderStyle.None, AllowUserToResizeRows = false, ColumnHeadersHeight = 36,
                ColumnHeadersHeightSizeMode = DataGridViewColumnHeadersHeightSizeMode.DisableResizing, AutoSizeColumnsMode = DataGridViewAutoSizeColumnsMode.Fill,
                Font = UI.F(9.5f, FontStyle.Regular)
            };
            grid.RowTemplate.Height = 36;
            grid.DefaultCellStyle.Padding = new Padding(2, 0, 0, 0);
            return grid;
        }

        void LoadTests()
        {
            if (testsList == null) return;
            testsList.Rows.Clear();
            if (!Directory.Exists(logsRoot))
                return;
            foreach (string dir in Directory.GetDirectories(logsRoot).OrderByDescending(d => d)) {
                var s = new KeyFile(Path.Combine(dir, "session.ini"));
                if (!s.Exists)
                    continue;
                int row = testsList.Rows.Add(
                    s.Get("start", Path.GetFileName(dir)), s.Get("preset", "?"), s.Get("minutes", "running"),
                    s.Get("speed_min", "-") + " / " + s.Get("speed_avg", "-"), s.Get("max_players", "-"),
                    s.Get("result", server != null && dir == testDir ? "running" : "?"), FolderSize(dir));
                testsList.Rows[row].Tag = dir;
            }
            if (testsList.Rows.Count > 0)
                testsList.Rows[0].Selected = true;
            ShowTestNotes();
        }

        string SelectedTest()
        {
            return testsList.SelectedRows.Count == 0 ? null : (string)testsList.SelectedRows[0].Tag;
        }

        void ShowTestNotes()
        {
            string d = SelectedTest();
            string notes = d == null ? null : Path.Combine(d, "notes.txt");
            testNotes.Text = notes != null && File.Exists(notes) ? File.ReadAllText(notes) : "";
        }

        // The text of a past log in its own window. A long log shows its last part.
        void ReadTestLog(string dir)
        {
            string file = dir == null ? null : Path.Combine(dir, "server.log");
            if (file == null || !File.Exists(file)) { MessageBox.Show(this, "This log has no server.log.", Text); return; }
            const int Limit = 4 * 1024 * 1024;
            string text;
            using (var stream = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
            {
                bool cut = stream.Length > Limit;
                if (cut) stream.Seek(-Limit, SeekOrigin.End);
                using (var reader = new StreamReader(stream))
                    text = (cut ? "[Only the last 4 MB are shown.]\n" : "") + reader.ReadToEnd();
            }
            using (var form = new Form { Text = Path.GetFileName(dir), StartPosition = FormStartPosition.CenterParent, ClientSize = new Size(900, 560), Font = UI.F(9.5f, FontStyle.Regular) })
            {
                var box = new RichTextBox { Dock = DockStyle.Fill, ReadOnly = true, BorderStyle = BorderStyle.None, Font = new Font("Consolas", 9.5f), DetectUrls = false, WordWrap = false, Text = text, AccessibleName = "Log text" };
                form.Controls.Add(box);
                Skin.Window(form, UI.T);
                form.HandleCreated += delegate { Skin.Window(form, UI.T); };
                form.ShowDialog(this);
            }
        }

        // Deletes the folder of one past log, and its zip. The log of the run that is open stays.
        void DeleteTest(string dir)
        {
            if (dir == null) return;
            string full = Path.GetFullPath(dir).TrimEnd(Path.DirectorySeparatorChar);
            if (!string.Equals(Path.GetDirectoryName(full), Path.GetFullPath(logsRoot).TrimEnd(Path.DirectorySeparatorChar), StringComparison.OrdinalIgnoreCase)) return;
            if (server != null && string.Equals(dir, testDir, StringComparison.OrdinalIgnoreCase)) { MessageBox.Show(this, "This log is in use. Stop the server first.", Text); return; }
            if (MessageBox.Show(this, "Delete this log? It cannot be restored.", Text, MessageBoxButtons.YesNo) != DialogResult.Yes) return;
            try
            {
                AssertUpdatePath(full);
                Directory.Delete(full, true);
                string zip = Path.Combine(logsRoot, "test-" + Path.GetFileName(full) + ".zip");
                if (File.Exists(zip)) File.Delete(zip);
            }
            catch (Exception ex) { MessageBox.Show(this, "Cannot delete the log: " + ex.Message, Text); }
            LoadTests();
        }

        static void SaveNotes(string dir, string text)
        {
            if (dir != null && text.Trim() != "")
                File.WriteAllText(Path.Combine(dir, "notes.txt"), text);
        }

        // ------------------------------------------------------------ advanced settings

        Control AdvancedSettingsPage()
        {
            presetBox = Combo(180);
            presetBox.Items.AddRange(Presets);
            presetBox.SelectedIndexChanged += delegate { OnPreset(); };
            presetText = L("", false, true);
            profileBox = Option("Samples the function that the server runs, every millisecond, into profile.txt.");
            timersBox = Option("Writes the CPU time of each game section in the last tick, once each minute, in the log.");
            packetsBox = Option("Records network traffic, including player names and chat.");
            freezeBox = Option("Automatically dumps the memory when the server freezes for " + FreezeSeconds + " s.");
            dumpType = new Segmented("None", "Small (about 1 MB)", "Full (about 600 MB)");
            dumpType.Changed += delegate { OnCaptureChanged(); };
            var dump = new FlatButton("Save Memory Dump Now") { Margin = new Padding(0) };
            dump.Click += delegate { DumpNow("dump"); };
            return ScrollPage(delegate (TableLayoutPanel t)
            {
                Section(t, "Diagnostics");
                AddRow(t, "Preset", "A set of captures for a run. A change in the options below makes the preset Custom.", presetBox, null);
                Section(t, "Tools");
                AddRow(t, "Function Profiler", "Samples the running function every millisecond into profile.txt. Finds slow code.", profileBox, null);
                AddRow(t, "Section Timers", "Logs the CPU time of each game section in the last tick, once a minute.", timersBox, null);
                AddRow(t, "Network Packet Capture", "Records network traffic, including player names and chat.", packetsBox, null);
                Section(t, "Crash reports");
                AddRow(t, "Crash Dump", "Saved when the server crashes. Send it to the developers.", dumpType, null);
                AddRow(t, "Freeze Dump", null, freezeBox, null);
                AddRow(t, "Memory Dump", "A copy of the server memory. Send it to the developers to help find a problem.", dump, null);
            });
        }

        Switch Option(string hint)
        {
            var box = new Switch();
            box.Changed += delegate { OnCaptureChanged(); };
            UI.Tips.SetToolTip(box, hint);
            return box;
        }
    }
}
