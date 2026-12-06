// The OverRosa page of the Mods screen: the switch, the mod list, the policy of the server and the map notice.
// The server reads user/overrosa.ini at start and overrosa/host.ini while it runs. See docs/overrosa-base.md.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Text;
using System.Windows.Forms;
using SubVulpes.Ui;

namespace SubVulpes
{
    partial class LauncherForm
    {
        internal sealed class OverRosaMod
        {
            public string Folder = "", Id = "", Name = "", Version = "", Mark = "", Address = "";
            public bool Map, Required;
        }

        const string OverRosaDefaultRefusal = "This server does not take this client.";
        readonly List<OverRosaMod> overRosaMods = new List<OverRosaMod>();
        DataGridView overRosaGrid;
        Switch overRosaOn, consentPlayersOn;
        Dropdown overRosaPolicy, plainPolicy;
        TextField refusalBox;
        Label overRosaNotice;
        bool loadingOverRosa;

        string OverRosaOptionFile { get { return Path.Combine(folder, "user", "overrosa.ini"); } }
        string OverRosaPolicyFile { get { return Path.Combine(folder, "overrosa", "host.ini"); } }
        string OverRosaMarksFile { get { return Path.Combine(folder, "overrosa", "mods.ini"); } }
        string OverRosaModsFolder { get { return Path.Combine(folder, "overrosa", "mods"); } }

        // ------------------------------------------------------------ the page

        Control OverRosaPage()
        {
            overRosaOn = new Switch { AccessibleName = "OverRosa compatibility" };
            consentPlayersOn = new Switch { AccessibleName = "Show players on the consent screen" };
            overRosaPolicy = Combo(180, "Accept", "Ignore (no mods)", "Refuse");
            plainPolicy = Combo(180, "Accept", "Refuse");
            refusalBox = Field(380);
            refusalBox.Box.MaxLength = 128;
            overRosaOn.Changed += delegate { if (!loadingOverRosa) SaveOverRosaOption("overrosa_compat", overRosaOn.On); };
            consentPlayersOn.Changed += delegate { if (!loadingOverRosa) SaveOverRosaOption("show_players", consentPlayersOn.On); };
            overRosaPolicy.SelectedIndexChanged += delegate { if (!loadingOverRosa) SaveOverRosaPolicy(); };
            plainPolicy.SelectedIndexChanged += delegate { if (!loadingOverRosa) SaveOverRosaPolicy(); };
            refusalBox.Box.Leave += delegate { if (!loadingOverRosa) SaveOverRosaPolicy(); };

            overRosaGrid = Table();
            overRosaGrid.Columns.Add("n", "Name");
            overRosaGrid.Columns.Add("v", "Version");
            overRosaGrid.Columns.Add("k", "Category");
            overRosaGrid.Columns.Add("m", "Mark");
            overRosaGrid.Columns.Add("map", "Map");
            overRosaGrid.Columns.Add("a", "Address");
            overRosaGrid.Columns[0].FillWeight = 170;
            overRosaGrid.Columns[1].FillWeight = 70;
            overRosaGrid.Columns[2].FillWeight = 70;
            overRosaGrid.Columns[3].FillWeight = 130;
            overRosaGrid.Columns[4].FillWeight = 50;
            overRosaGrid.Columns[5].FillWeight = 150;
            overRosaGrid.AccessibleName = "OverRosa mods";

            overRosaNotice = L("", false, true);
            overRosaNotice.MaximumSize = new Size(740, 0);
            var refresh = new FlatButton("Refresh") { Glyph = "refresh", Margin = new Padding(0) };
            refresh.Click += delegate { LoadOverRosa(); };
            var open = new FlatButton("Open the folder") { Margin = new Padding(8, 0, 0, 0) };
            open.Click += delegate { OpenOverRosaFolder(); };

            var page = ScrollPage(delegate (TableLayoutPanel t)
            {
                Section(t, "Compatibility");
                AddRow(t, "OverRosa compatibility", "Lets OverRosa clients load the mods of this server.", overRosaOn, "Restart required");
                AddRow(t, "Show the players", "Shows the players to people who have not joined yet.", consentPlayersOn, "Restart required");
                Section(t, "The map");
                NoteRow(t, overRosaNotice);
                Section(t, "The mods");
                NoteRow(t, Hint("The list reads the folder overrosa/mods. The marks are in overrosa/mods.ini: required=, optional= and require_all=1. A mod change needs a restart."));
                AddRow(t, "The list", null, Inline(refresh, open), null);
                GridRow(t, overRosaGrid, 230);
                Section(t, "The policy");
                AddRow(t, "OverRosa clients", "What a client with OverRosa gets.", overRosaPolicy, null);
                AddRow(t, "Other clients", "What a client without OverRosa, such as the original game, gets.", plainPolicy, null);
                AddRow(t, "Refusal text", "The text of a refused client, at most 128 characters. A map mod adds its own text.", refusalBox, null);
                NoteRow(t, Hint("The policy reloads while the server runs."));
            });
            LoadOverRosa();
            return page;
        }

        static Label Hint(string text)
        {
            var label = L(text, false, true);
            label.Tag = "hint";
            label.MaximumSize = new Size(740, 0);
            return label;
        }

        // A row that holds a text that may use many lines.
        static void NoteRow(TableLayoutPanel t, Label label)
        {
            int row = t.RowCount++;
            t.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            label.Anchor = AnchorStyles.Left;
            label.Margin = new Padding(0, 4, 0, 8);
            t.Controls.Add(label, 0, row);
            t.SetColumnSpan(label, 4);
        }

        // A row that holds a table of a fixed height.
        static void GridRow(TableLayoutPanel t, Control grid, int height)
        {
            int row = t.RowCount++;
            t.RowStyles.Add(new RowStyle(SizeType.Absolute, height + 8));
            var host = new Panel { Dock = DockStyle.Fill, Margin = new Padding(0, 0, 0, 8) };
            grid.Dock = DockStyle.Fill;
            host.Controls.Add(grid);
            t.Controls.Add(host, 0, row);
            t.SetColumnSpan(host, 4);
        }

        // ------------------------------------------------------------ reading

        void LoadOverRosa()
        {
            if (overRosaGrid == null) return;
            loadingOverRosa = true;
            var option = new KeyFile(OverRosaOptionFile);
            overRosaOn.On = option.Get("overrosa_compat", "0") == "1";
            consentPlayersOn.On = option.Get("show_players", "0") == "1";
            var policy = new KeyFile(OverRosaPolicyFile);
            overRosaPolicy.SelectedIndex = PolicyIndex(policy.Get("overrosa", "accept"));
            plainPolicy.SelectedIndex = policy.Get("vanilla", "accept") == "refuse" ? 1 : 0;
            string refusal = policy.Get("refusal", OverRosaDefaultRefusal);
            refusalBox.Text = refusal.Length == 0 ? OverRosaDefaultRefusal : refusal;
            ReadOverRosaMods();
            overRosaGrid.Rows.Clear();
            foreach (var m in overRosaMods) {
                int r = overRosaGrid.Rows.Add(m.Name, m.Version, "Mod", m.Mark, m.Map ? "Yes" : "No", m.Address);
                overRosaGrid.Rows[r].Tag = m;
            }
            var maps = overRosaMods.Where(m => m.Map).Select(m => m.Name).ToList();
            overRosaNotice.Text = maps.Count == 0
                ? "No mod brings map files. A client without OverRosa sees the normal game."
                : "A mod brings map files: " + string.Join(", ", maps.ToArray()) + ". A client without map support joins a holding game for 10 seconds, and the server tells it to use OverRosa.";
            loadingOverRosa = false;
        }

        static int PolicyIndex(string value)
        {
            switch ((value ?? "").Trim().ToLowerInvariant()) {
            case "ignore": return 1;
            case "refuse": return 2;
            default: return 0;
            }
        }

        static string PolicyValue(int index)
        {
            return index == 1 ? "ignore" : index == 2 ? "refuse" : "accept";
        }

        // Reads the marks of overrosa/mods.ini and the folders of overrosa/mods. A folder that no line names keeps
        // the required= of its mod.ini. A line that the reader does not know stays as it is.
        void ReadOverRosaMods()
        {
            overRosaMods.Clear();
            bool requireAll = false;
            var required = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            var optional = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            var addresses = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            foreach (string line in MarkLines()) {
                int at = line.IndexOf('=');
                string key = line.Substring(0, at).Trim().ToLowerInvariant(), value = line.Substring(at + 1).Trim();
                if (key == "require_all") requireAll = value == "1";
                else if (key == "required") foreach (string id in SplitList(value)) required.Add(id);
                else if (key == "optional") foreach (string id in SplitList(value)) optional.Add(id);
                else if (key == "github") {
                    string[] part = value.Split(new[] { ' ', '\t' }, 2, StringSplitOptions.RemoveEmptyEntries);
                    if (part.Length == 2) addresses[part[0]] = part[1];
                }
            }
            if (!Directory.Exists(OverRosaModsFolder)) return;
            foreach (string dir in Directory.GetDirectories(OverRosaModsFolder).OrderBy(d => d, StringComparer.OrdinalIgnoreCase)) {
                if ((new DirectoryInfo(dir).Attributes & FileAttributes.ReparsePoint) != 0) continue;
                string ini = Path.Combine(dir, "mod.ini");
                if (!System.IO.File.Exists(ini) || new FileInfo(ini).Length > 65536) continue;
                var manifest = new KeyFile(ini);
                var mod = new OverRosaMod {
                    Folder = Path.GetFileName(dir),
                    Id = manifest.Get("id", Path.GetFileName(dir)),
                    Name = manifest.Get("name", Path.GetFileName(dir)),
                    Version = manifest.Get("version", ""),
                };
                mod.Map = HasMapFiles(dir);
                bool ownerRequired = required.Contains(mod.Folder) || required.Contains(mod.Id);
                bool ownerOptional = optional.Contains(mod.Folder) || optional.Contains(mod.Id);
                bool manifestRequired = manifest.Get("required", "0") == "1";
                if (mod.Map) mod.Mark = "Required (map)";
                else if (requireAll) mod.Mark = "Required (all)";
                else if (ownerRequired) mod.Mark = "Required (owner)";
                else if (ownerOptional) mod.Mark = "Optional (owner)";
                else if (manifestRequired) mod.Mark = "Required (mod)";
                else mod.Mark = "Optional";
                mod.Required = mod.Map || requireAll || ownerRequired || manifestRequired;
                string baseAddress;
                mod.Address = addresses.TryGetValue(mod.Folder, out baseAddress) || addresses.TryGetValue(mod.Id, out baseAddress) ? baseAddress : "This server";
                overRosaMods.Add(mod);
            }
        }

        // The key=value lines of overrosa/mods.ini. A missing file gives no line.
        IEnumerable<string> MarkLines()
        {
            if (!System.IO.File.Exists(OverRosaMarksFile)) yield break;
            foreach (string raw in System.IO.File.ReadAllLines(OverRosaMarksFile, Encoding.Default)) {
                string line = raw.Trim();
                if (line.Length == 0 || line[0] == '#' || line[0] == ';') continue;
                if (line.IndexOf('=') < 1) continue;
                yield return line;
            }
        }

        static IEnumerable<string> SplitList(string text)
        {
            return (text ?? "").Split(new[] { ',', ' ', '\t', '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries);
        }

        // A map mod has a file of a world slot: data/city.sbc, data/building/*.sbb or data/block/*.sbl.
        static bool HasMapFiles(string root)
        {
            string basePath = Path.GetFullPath(root).TrimEnd(Path.DirectorySeparatorChar);
            var pending = new Stack<string>();
            pending.Push(basePath);
            while (pending.Count > 0) {
                string dir = pending.Pop();
                try {
                    foreach (string file in Directory.GetFiles(dir)) {
                        string path = file.Substring(basePath.Length).TrimStart(Path.DirectorySeparatorChar).Replace('\\', '/');
                        string extension = Path.GetExtension(file).ToLowerInvariant();
                        if (path.Equals("data/city.sbc", StringComparison.OrdinalIgnoreCase)) return true;
                        if (extension == ".sbb" && path.StartsWith("data/building/", StringComparison.OrdinalIgnoreCase)) return true;
                        if (extension == ".sbl" && path.StartsWith("data/block/", StringComparison.OrdinalIgnoreCase)) return true;
                    }
                    foreach (string sub in Directory.GetDirectories(dir))
                        if ((new DirectoryInfo(sub).Attributes & FileAttributes.ReparsePoint) == 0) pending.Push(sub);
                } catch (Exception) { }
            }
            return false;
        }

        // ------------------------------------------------------------ writing

        void SaveOverRosaOption(string key, bool on)
        {
            try {
                Directory.CreateDirectory(Path.GetDirectoryName(OverRosaOptionFile));
                var option = new KeyFile(OverRosaOptionFile);
                option.Set(key, on ? "1" : "0");
                option.Save();
                message.Text = "OverRosa: " + (on ? "on" : "off") + ". The change applies at the next start.";
            } catch (Exception ex) {
                message.Text = "Cannot write " + Path.GetFileName(OverRosaOptionFile) + ": " + ex.Message;
            }
        }

        void SaveOverRosaPolicy()
        {
            try {
                Directory.CreateDirectory(Path.GetDirectoryName(OverRosaPolicyFile));
                var policy = new KeyFile(OverRosaPolicyFile);
                policy.Set("overrosa", PolicyValue(overRosaPolicy.SelectedIndex));
                policy.Set("vanilla", plainPolicy.SelectedIndex == 1 ? "refuse" : "accept");
                string refusal = refusalBox.Text.Trim();
                policy.Set("refusal", refusal.Length == 0 ? OverRosaDefaultRefusal : refusal);
                policy.Save();
                message.Text = "The OverRosa policy is saved. It applies while the server runs.";
            } catch (Exception ex) {
                message.Text = "Cannot write " + Path.GetFileName(OverRosaPolicyFile) + ": " + ex.Message;
            }
        }

        void OpenOverRosaFolder()
        {
            string path = File.Exists(OverRosaMarksFile) ? Path.GetDirectoryName(OverRosaMarksFile) : folder;
            if (!Directory.Exists(path)) {
                message.Text = "The server makes the folder overrosa at its first start.";
                return;
            }
            System.Diagnostics.Process.Start("explorer.exe", "\"" + path + "\"");
        }
    }
}
