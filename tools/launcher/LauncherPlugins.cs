// The Plugins page: the table of plugins, the detail panel with its three tabs, and the catalog.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows.Forms;
using SubVulpes.Ui;

namespace SubVulpes
{
    partial class LauncherForm
    {
        readonly List<PluginMetadata> plugins = new List<PluginMetadata>();
        DataGridView pluginGrid;
        Panel pluginDetail;
        SearchBox pluginSearch;
        Switch nativeBypass;
        bool rebuilding;
        int pluginTab, sortColumn = -1;
        bool sortAscending = true;
        string selectedPluginId;
        OverRosaMod selectedMod;
        // What the table lists with OverRosa compatibility on: 0 plugins and mods, 1 plugins, 2 mods.
        int kindFilter;
        Dropdown pluginKind;
        FlatButton installButton;
        readonly List<Control> pluginSubPages = new List<Control>();
        readonly Dictionary<string, Image> pluginIcons = new Dictionary<string, Image>();
        readonly List<TabLabel> pluginSubTabs = new List<TabLabel>();

        // The columns that the user can hide: Version, Status, Risk, Source, Author and Skippable.
        static readonly int[] TableColumns = { 1, 2, 3, 4, 5, 7 };
        // The room at the left of a name for the icon of its kind.
        const int KindIconRoom = 28;

        // The permissions of a plugin, in the style of the permissions of a Discord role: a group, a name
        // (a verb and a noun) and a tooltip. The groups give the Scope. The order of this list is the order of the groups.
        sealed class Permission
        {
            public string Key, Group, Name, Tip;
            public Permission(string key, string group, string name, string tip) { Key = key; Group = group; Name = name; Tip = tip; }
        }

        static readonly Permission[] Permissions = {
            new Permission("read", "Game", "Read Game Data", "Read the state of the game."),
            new Permission("write", "Game", "Write Game Data", "Change the state of the game."),
            new Permission("props", "Game", "Change Props", "Change props and objects."),
            new Permission("settings", "Game", "Change Game Rules", "Change the game rules."),
            new Permission("engine", "Game", "Change Engine Behavior", "Change engine behavior."),
            new Permission("economy", "Economy", "Manage Economy", "Change money."),
            new Permission("shop", "Economy", "Manage Shops", "Change the shops."),
            new Permission("mission", "Missions", "Manage Missions", "Control missions."),
            new Permission("ai", "AI", "Manage AI", "Control the AI characters."),
            new Permission("network", "Players", "View Player IPs", "Read the IP addresses of players."),
            new Permission("player_input", "Players", "Control Player Input", "Drive the input of real players."),
            new Permission("config", "Server", "Change Server Settings", "Read and change server settings."),
            new Permission("server_control", "Server", "Manage Server", "Save the accounts and stop the server."),
            new Permission("console", "Server", "Use Console", "Run plugin commands as the server console."),
            new Permission("plugins", "Plugins", "Manage Other Plugins", "Control other plugins."),
            new Permission("storage", "Storage", "Use Own Storage", "Save its own files.") };
        // A native plugin has every permission, like the Administrator of a Discord role.
        static readonly Permission NativePermission = new Permission("native", "Administrator", "Run Native Code", "Run inside the server with full access.");

        static Permission PermissionOf(string key)
        {
            foreach (var p in Permissions) if (p.Key == key) return p;
            return new Permission(key, "Other", key, "A permission that this launcher does not know.");
        }

        // The name of a permission, for the review window of an install.
        static string PermissionName(string key) { return PermissionOf(key).Name; }

        // ------------------------------------------------------------ data

        // The risk follows the rules of the review: native code is the highest, a plugin that only reads or keeps its own data is low.
        // The words of a table: "low" is "Low", so that every cell starts with a capital letter.
        static string Capital(string text)
        {
            return string.IsNullOrEmpty(text) ? "" : char.ToUpperInvariant(text[0]) + text.Substring(1);
        }

        // The words of the risk levels. The highest level is native code, which has full access.
        static string RiskText(string level)
        {
            return level == "highest" ? "Full access" : Capital(level);
        }

        static string RiskOf(PluginMetadata m)
        {
            if (m.Runtime == "native") return "highest";
            foreach (string c in m.Capabilities.Split(new[] { ',' }, StringSplitOptions.RemoveEmptyEntries))
                if (c != "read" && c != "storage" && c != "config") return "high";
            return "low";
        }

        // A plugin whose id starts with "sv." comes from the SubVulpes project.
        static string SourceOf(PluginMetadata m)
        {
            return m.Id.StartsWith("sv.", StringComparison.Ordinal) ? "Official" : "Local";
        }

        // The author comes from the manifest. Without one, the name stays empty.
        static string AuthorOf(PluginMetadata m)
        {
            return m.Author;
        }

        static string ByLine(string author, string version)
        {
            string by = "by " + (author.Length > 0 ? author : "Unknown");
            string v = version.Length > 0 ? "v" + version : "";
            return by.Length > 0 && v.Length > 0 ? by + " · " + v : by + v;
        }

        string SourceOfPlugin(PluginMetadata m)
        {
            // The catalog knows best. Without it, the id decides.
            var entry = catalog.FirstOrDefault(c => c.Id == m.Id);
            return entry != null && entry.Source.Length > 0 ? entry.Source : SourceOf(m);
        }

        static string StateText(string state)
        {
            switch (state) {
            // The status says only if the plugin is on. It does not change when the server runs or stops.
            case "active":
            case "ready": return "On";
            case "disabled": return "Off";
            case "failed": return "Error";
            case "restart": return "Restart needed";
            case "approval": return "Approval Needed";
            default: return state ?? "";
            }
        }

        static Color StateColor(string state)
        {
            return state == "active" || state == "ready" ? UI.T.Ok : state == "restart" || state == "approval" ? UI.T.Warn : state == "failed" ? UI.T.Bad : UI.T.Muted;
        }

        static Color RiskColor(string risk)
        {
            return risk == "low" ? UI.T.Ok : risk == "high" ? UI.T.Warn : UI.T.Bad;
        }

        // An action takes the id of a parsed row and nothing else. The text of the display never becomes an id.
        internal static string PluginActionId(string id)
        {
            return id != null && PluginId(id) ? id : null;
        }

        PluginMetadata FindPlugin(string id)
        {
            return plugins.FirstOrDefault(p => p.Id == id);
        }

        // Everything that the table and the detail panel show. A row with the same key needs no redraw.
        static string PluginKey(PluginMetadata m)
        {
            return string.Join("|", new[] { m.Id, m.Version, m.Hash, m.PackageHash, m.State, m.Required, m.Reason, m.ManifestHash,
                m.Runtime, m.Capabilities, m.Name, m.Description, m.Author, m.Homepage });
        }

        void ReadPluginLine(string line)
        {
            PluginMetadata metadata = ParsePluginRow(line, false);
            if (metadata == null) return;
            int at = plugins.FindIndex(p => p.Id == metadata.Id);
            if (at >= 0 && PluginKey(plugins[at]) == PluginKey(metadata)) return;
            if (at < 0) plugins.Add(metadata);
            else plugins[at] = metadata;
            RebuildPlugins();
        }

        // A whole list at once. The table redraws one time, and not at all when nothing changed. This keeps the page from flickering.
        void ReplacePlugins(List<PluginMetadata> fresh)
        {
            if (fresh.Count == plugins.Count && fresh.Zip(plugins, (a, b) => PluginKey(a) == PluginKey(b)).All(same => same)) return;
            plugins.Clear();
            plugins.AddRange(fresh);
            RebuildPlugins();
        }

        void ClearPlugins()
        {
            plugins.Clear();
            pluginIcons.Clear();
            RebuildPlugins();
        }

        string SelectedPlugin()
        {
            if (selectedPluginId == null || FindPlugin(selectedPluginId) == null) {
                message.Text = "Select a plugin in the list first.";
                return null;
            }
            return selectedPluginId;
        }

        // The columns that sort the table: the ones that hold text. The switch column does not.
        static bool SortableColumn(int column) { return (column >= 0 && column <= 5) || column == 7; }

        // The text that a column sorts by. A plugin has no Skippable mark, so it sorts before the mods.
        string SortKey(object item, int column)
        {
            var p = item as PluginMetadata;
            if (p != null)
                return column == 0 ? p.DisplayName : column == 1 ? p.Version : column == 2 ? StateLabel(p) : column == 4 ? SourceOfPlugin(p) :
                    column == 5 ? AuthorOf(p) : column == 7 ? "" : RiskRank(RiskOf(p));
            var m = (OverRosaMod)item;
            return column == 0 ? m.Name : column == 1 ? m.Version : column == 2 ? ModStateLabel(m) : column == 4 ? ModSource(m) :
                column == 5 ? m.Author : column == 7 ? (ModSkippable(m) ? "Yes" : "No") : RiskRank(ModRisk(m));
        }

        // The risk sorts from low to highest. A mod that is still scanned has no risk yet and sorts first.
        static string RiskRank(string level)
        {
            return level == "low" ? "1" : level == "high" ? "2" : level == null ? "0" : "3";
        }

        // The words of the Status column for a mod.
        string ModStateLabel(OverRosaMod m)
        {
            return ModWaits(m) ? "Restart Required" : m.Enabled ? "On" : "Off";
        }

        bool ItemMatches(object item, string term)
        {
            var p = item as PluginMetadata;
            if (p != null) return p.DisplayName.IndexOf(term, StringComparison.OrdinalIgnoreCase) >= 0 || p.Id.IndexOf(term, StringComparison.OrdinalIgnoreCase) >= 0;
            var m = (OverRosaMod)item;
            return m.Name.IndexOf(term, StringComparison.OrdinalIgnoreCase) >= 0 || m.Id.IndexOf(term, StringComparison.OrdinalIgnoreCase) >= 0;
        }

        void RebuildPlugins()
        {
            if (pluginGrid == null) return;
            rebuilding = true;
            // The plugins of the server and, with OverRosa compatibility on, its mods. The status of a mod shows On or Off:
            // the folder overrosa/mods is on, overrosa/disabled is off. The Skippable column says if a player can join without it.
            // Without a sorted column the table keeps the order that the user made by dragging the rows.
            bool sortedByColumn = SortableColumn(sortColumn);
            var items = AllItems();
            var sorted = sortedByColumn ? items : CustomOrder(items);
            string term = pluginSearch == null ? "" : pluginSearch.Text.Trim();
            if (sortedByColumn) {
                // A stable sort: items with the same text keep the order of the list.
                int column = sortColumn;
                var numbered = sorted.Select((o, i) => new { o, i, key = SortKey(o, column) });
                var ordered = sortAscending ? numbered.OrderBy(x => x.key, StringComparer.OrdinalIgnoreCase) : numbered.OrderByDescending(x => x.key, StringComparer.OrdinalIgnoreCase);
                sorted = ordered.ThenBy(x => x.i).Select(x => x.o).ToList();
            }
            var shown = new List<object>();
            foreach (var p in sorted)
                if (term.Length == 0 || ItemMatches(p, term)) shown.Add(p);
            pluginGrid.Rows.Clear();
            // The column of the switches is as wide as its gutter, the switch and a small margin.
            pluginGrid.Columns[6].Width = SwitchGutter + 36 + 14;
            AddItemRows(sorted, shown, term);
            foreach (DataGridViewColumn col in pluginGrid.Columns)
                col.HeaderCell.SortGlyphDirection = col.Index == sortColumn ? (sortAscending ? SortOrder.Ascending : SortOrder.Descending) : SortOrder.None;
            // A kind that the filter hides cannot stay chosen.
            if (!overRosaMode || kindFilter == 1) selectedMod = null;
            if (kindFilter == 2) selectedPluginId = null;
            // The list of mods was read again. The chosen mod is the new object of the same folder, and its row stays chosen.
            if (selectedMod != null) {
                string chosenFolder = selectedMod.Folder;
                selectedMod = overRosaMods.FirstOrDefault(x => string.Equals(x.Folder, chosenFolder, StringComparison.OrdinalIgnoreCase));
                DataGridViewRow chosenRow = selectedMod == null ? null : pluginGrid.Rows.Cast<DataGridViewRow>().FirstOrDefault(r => ReferenceEquals(r.Tag, selectedMod));
                if (chosenRow != null) pluginGrid.CurrentCell = chosenRow.Cells[0];
            }
            rebuilding = false;
            if (selectedMod == null && (selectedPluginId == null || FindPlugin(selectedPluginId) == null)) {
                // The first plugin row of the table, which may stand under a folder row. Without a plugin, the first mod.
                DataGridViewRow first = pluginGrid.Rows.Cast<DataGridViewRow>().FirstOrDefault(r => r.Tag is PluginMetadata);
                selectedPluginId = first == null ? null : ((PluginMetadata)first.Tag).Id;
                if (first != null) pluginGrid.CurrentCell = first.Cells[0];
                else {
                    DataGridViewRow firstMod = pluginGrid.Rows.Cast<DataGridViewRow>().FirstOrDefault(r => r.Tag is OverRosaMod);
                    if (firstMod != null) {
                        selectedMod = (OverRosaMod)firstMod.Tag;
                        pluginGrid.CurrentCell = firstMod.Cells[0];
                    }
                }
            }
            RenderPluginDetail();
            // The risk of a mod comes from a scan of its files. The scan runs in the background and draws the table again.
            LoadModContent();
        }

        // ------------------------------------------------------------ the page

        Control PluginsHost()
        {
            var host = new TableLayoutPanel { ColumnCount = 1, RowCount = 2, Dock = DockStyle.Fill };
            host.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            host.RowStyles.Add(new RowStyle(SizeType.Absolute, 40));
            host.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
            // The band runs edge to edge under the tab bar and has a line below it, so that it reads as a part of the bar.
            var strip = new RuledPanel { Dock = DockStyle.Fill, Padding = new Padding(16, 0, 16, 0), Tag = "subbar", Margin = new Padding(0) };
            var area = new Panel { Dock = DockStyle.Fill, Padding = new Padding(16, 8, 16, 10) };
            string[] names = { "My Plugins", "Workshop" };
            Control[] subs = { PluginsPage(), CatalogPage() };
            for (int i = names.Length - 1; i >= 0; i--) {
                var tab = new TabLabel(names[i]) { Selected = i == 0, Sub = true };
                int index = i;
                tab.Click += delegate { ShowPluginSub(index); };
                pluginSubTabs.Insert(0, tab);
                strip.Controls.Add(tab);
                subs[i].Dock = DockStyle.Fill;
                subs[i].Visible = i == 0;
                area.Controls.Add(subs[i]);
                pluginSubPages.Insert(0, subs[i]);
            }
            host.Controls.Add(strip, 0, 0);
            host.Controls.Add(area, 0, 1);
            return host;
        }

        void ShowPluginSub(int k)
        {
            if (k == 1) {
                // The saved catalog shows at once. The Workshop answers a moment later.
                if (!storeAsked && storeEntries.Count == 0) {
                    string saved = ReadStoreCache(StoreCacheFolder());
                    try { if (saved != null) storeEntries.AddRange(ParseStoreIndex(saved, StoreCacheFolder())); } catch (Exception) { }
                }
                LoadCatalog();
                RenderCatalog();
                if (!storeAsked) { var read = RefreshStore(); }
            }
            for (int n = 0; n < pluginSubPages.Count; n++) {
                pluginSubPages[n].Visible = n == k;
                pluginSubTabs[n].Selected = n == k;
                pluginSubTabs[n].Invalidate();
            }
        }

        // ------------------------------------------------------------ catalog

        // One plugin of catalog.json. Icon and Images are picture files, File is the package. A path is in the server folder, or absolute.
        // An entry of the Workshop (Remote) has its package in the Workshop. Its Icon and Images are files in the cache.
        internal sealed class CatalogEntry
        {
            public string Id = "", Name = "", Description = "", Author = "", Version = "", Source = "", File = "", Icon = "";
            public string Channel = "stable", License = "", PackageFile = "", Sha256 = "", IconRemote = "", Runtime = "";
            // "plugin" or "mod". A mod entry shows only with OverRosa compatibility on.
            public string Kind = "plugin";
            public long Size;
            public bool Remote;
            public readonly List<string> Images = new List<string>(), ImageRemote = new List<string>();
            // Every version that the index lists, newest first. The fields above describe the newest one.
            public readonly List<StoreVersion> Versions = new List<StoreVersion>();
            // What the entry asks for, as the index lists it. A version may list its own.
            public readonly List<string> Capabilities = new List<string>();
        }

        // One version of a plugin in the Workshop index.
        internal sealed class StoreVersion
        {
            public string Version = "", PackageFile = "", Sha256 = "", ServerMin = "", Channel = "stable", Changelog = "", Breaking = "";
            public long Size;
            public int MinApi = 1;
            public readonly List<string> Capabilities = new List<string>();
        }

        readonly List<CatalogEntry> catalog = new List<CatalogEntry>();
        readonly Dictionary<string, Image> catalogPictures = new Dictionary<string, Image>();
        Panel catalogList, catalogDetail, catalogBar;
        SearchBox catalogSearch;
        // Two filters. The first picks the seal (All, Official, Community). The second picks the kind (All, Plugins, Mods)
        // and shows only with OverRosa compatibility on, like the filter of My Plugins & Mods.
        Dropdown catalogSource, catalogType;
        FlatButton catalogReload;
        string catalogProblem = "";

        static string CatalogText(Dictionary<string, object> d, string key, int maximum)
        {
            object v;
            if (!d.TryGetValue(key, out v) || !(v is string)) return "";
            string text = ((string)v).Trim();
            foreach (char c in text) if (c < ' ') return "";
            return text.Length > maximum ? text.Substring(0, maximum) : text;
        }

        // Reads catalog.json from the server folder: a list of objects with id, name, description, author, version, source, file, icon and images.
        void LoadCatalog()
        {
            catalog.Clear();
            foreach (Image picture in catalogPictures.Values) if (picture != null) picture.Dispose();
            catalogPictures.Clear();
            catalogProblem = "";
            ReadLocalCatalog();
            // The Workshop adds what the local file does not name. A beta or experimental plugin shows only with Include Beta Versions.
            foreach (CatalogEntry e in storeEntries)
                if (catalog.All(c => c.Id != e.Id || c.Kind != e.Kind) && (e.Kind == "plugin" || overRosaMode) && (e.Channel == "stable" || previewsBox.On)) catalog.Add(e);
            if (catalogProblem.Length == 0) catalogProblem = storeProblem;
        }

        // catalog.json in the server folder is for developers and for tests. Its entries come first.
        void ReadLocalCatalog()
        {
            string path = Path.Combine(folder, "catalog.json");
            if (!System.IO.File.Exists(path)) return;
            try {
                var items = new JavaScriptSerializer().DeserializeObject(System.IO.File.ReadAllText(path, Encoding.UTF8)) as object[];
                if (items == null) throw new IOException("The file must hold a list.");
                foreach (object item in items) {
                    var d = item as Dictionary<string, object>;
                    if (d == null) continue;
                    var entry = new CatalogEntry { Id = CatalogText(d, "id", 47) };
                    if (!PluginId(entry.Id)) continue;
                    // Only plugins exist now. The kinds mod and bundle are reserved for later and the list skips them.
                    string kind = CatalogText(d, "kind", 16);
                    if (kind.Length > 0 && kind != "plugin") continue;
                    entry.Name = CatalogText(d, "name", 48);
                    if (entry.Name.Length == 0) entry.Name = entry.Id;
                    entry.Description = CatalogText(d, "description", 600);
                    entry.Author = CatalogText(d, "author", 48);
                    entry.Version = CatalogText(d, "version", 23);
                    entry.Source = CatalogText(d, "source", 16);
                    entry.File = CatalogText(d, "file", 260);
                    entry.Icon = CatalogText(d, "icon", 260);
                    object images;
                    if (d.TryGetValue("images", out images) && images is object[])
                        foreach (object image in (object[])images)
                            if (image is string && entry.Images.Count < 8) entry.Images.Add((string)image);
                    catalog.Add(entry);
                }
            } catch (Exception ex) {
                catalog.Clear();
                catalogProblem = "Cannot read catalog.json: " + ex.Message;
            }
        }

        string CatalogPath(string given)
        {
            return Path.IsPathRooted(given) ? given : Path.Combine(folder, given);
        }

        string CatalogPackage(CatalogEntry entry)
        {
            if (entry.File.Length == 0) return null;
            string full = CatalogPath(entry.File);
            return System.IO.File.Exists(full) ? full : null;
        }

        // A picture of the catalog. A file that is too big or not a PNG or JPEG gives nothing.
        Image CatalogPicture(string given)
        {
            if (string.IsNullOrEmpty(given)) return null;
            string full = CatalogPath(given);
            Image picture;
            if (catalogPictures.TryGetValue(full, out picture)) return picture;
            picture = LoadPicture(full, 5 * 1024 * 1024);
            catalogPictures[full] = picture;
            return picture;
        }

        // A PNG or JPEG file up to a size limit, copied into memory so that the file stays free. Anything else gives nothing.
        static Image LoadPicture(string full, long limit)
        {
            try {
                var info = new FileInfo(full);
                string extension = info.Extension.ToLowerInvariant();
                if (info.Exists && info.Length <= limit && (extension == ".png" || extension == ".jpg" || extension == ".jpeg"))
                    using (var stream = System.IO.File.OpenRead(full))
                    using (var raw = Image.FromStream(stream))
                        return new Bitmap(raw);
            } catch (Exception) { }
            return null;
        }

        // The icon of an installed plugin: the file that its manifest names in `icon=`, from the plugin folder. No icon gives nothing.
        Image PluginIcon(string id)
        {
            Image picture;
            if (pluginIcons.TryGetValue(id, out picture)) return picture;
            try {
                string dir = Path.Combine(folder, "plugins", id);
                string ini = Path.Combine(dir, "plugin.ini");
                if (System.IO.File.Exists(ini) && new FileInfo(ini).Length <= 65536) {
                    Match m = Regex.Match(System.IO.File.ReadAllText(ini, Encoding.ASCII), @"(?m)^icon=([a-z0-9][a-z0-9._-]{0,43}\.png)\s*$");
                    if (m.Success) picture = LoadPicture(Path.Combine(dir, m.Groups[1].Value), 131072);
                }
            } catch (Exception) { picture = null; }
            pluginIcons[id] = picture;
            return picture;
        }

        Control CatalogPage()
        {
            var page = new Panel();
            catalogBar = new Panel { Dock = DockStyle.Top, Height = 46 };
            catalogSearch = new SearchBox(260) { Location = new Point(0, 6), Height = 34 };
            catalogSource = new Dropdown(130) { Location = new Point(272, 6), Height = 34, AccessibleName = "Source" };
            catalogSource.Items.AddRange(new object[] { "All", "Official", "Community" });
            catalogSource.SelectedIndex = 0;
            catalogType = new Dropdown(130) { Location = new Point(414, 6), Height = 34, Visible = false, AccessibleName = "Show" };
            catalogType.Items.AddRange(new object[] { "All", "Plugins", "Mods" });
            catalogType.SelectedIndex = 0;
            catalogSearch.TextChanged += delegate { RenderCatalog(); };
            catalogSource.SelectedIndexChanged += delegate { RenderCatalog(); };
            catalogType.SelectedIndexChanged += delegate { RenderCatalog(); };
            catalogReload = new FlatButton("Refresh") { Glyph = "refresh", Location = new Point(414, 6) };
            catalogReload.Click += async delegate { await RefreshStore(); };
            catalogBar.Controls.Add(catalogSearch);
            catalogBar.Controls.Add(catalogSource);
            catalogBar.Controls.Add(catalogType);
            catalogBar.Controls.Add(catalogReload);
            catalogList = new Panel { Dock = DockStyle.Fill, AutoScroll = true };
            catalogDetail = new Panel { Dock = DockStyle.Fill, AutoScroll = true, Visible = false };
            page.Controls.Add(catalogList);
            page.Controls.Add(catalogDetail);
            page.Controls.Add(catalogBar);
            catalogBar.SendToBack();
            catalogList.BringToFront();
            return page;
        }

        // The kind filter shows with mods in the catalog. Without OverRosa it hides and the list shows plugins alone.
        void ApplyCatalogType(bool on)
        {
            if (catalogType == null) return;
            catalogType.Visible = on;
            catalogReload.Location = new Point(on ? 556 : 414, 6);
            if (!on) catalogType.SelectedIndex = 0;
        }

        void RenderCatalog()
        {
            if (catalogList == null) return;
            // The list shows again. A plugin page closes.
            catalogDetail.Visible = false;
            catalogList.Visible = true;
            catalogBar.Visible = true;
            catalogList.SuspendLayout();
            catalogList.Controls.Clear();
            string term = catalogSearch.Text.Trim();
            int fromSource = catalogSource.SelectedIndex, fromType = catalogType.SelectedIndex;
            string source = fromSource == 1 ? "Official" : fromSource == 2 ? "Community" : null;
            string kind = fromType == 1 ? "plugin" : fromType == 2 ? "mod" : null;
            var shown = catalog.Where(c => (source == null || c.Source == source) && (kind == null || c.Kind == kind) &&
                (term.Length == 0 || c.Name.IndexOf(term, StringComparison.OrdinalIgnoreCase) >= 0 || c.Description.IndexOf(term, StringComparison.OrdinalIgnoreCase) >= 0)).ToList();
            if (shown.Count == 0) catalogList.Controls.Add(EmptyCatalog());
            // Each card docks at the top, so the first plugin is added last.
            for (int i = shown.Count - 1; i >= 0; i--) catalogList.Controls.Add(CatalogCard(shown[i]));
            Skin.Apply(catalogList);
            catalogList.ResumeLayout();
        }

        Control EmptyCatalog()
        {
            var card = new Surface { Dock = DockStyle.Top, Height = 150 };
            string why = catalogProblem.Length > 0 ? catalogProblem :
                catalog.Count > 0 ? "No plugin matches the search." :
                "The Workshop has no plugin that this launcher can show, and no saved catalog exists yet. Select Refresh when the computer is online. Or install a plugin from a file.";
            var title = L(catalog.Count > 0 ? "Nothing to show" : "The Workshop is empty", true, false);
            title.Font = UI.F(11f, FontStyle.Bold);
            title.Location = new Point(24, 22);
            var text = L(why, false, true);
            text.MaximumSize = new Size(620, 0);
            text.Location = new Point(24, 54);
            var install = new FlatButton(InstallLabel()) { Glyph = "download", Location = new Point(24, 100) };
            install.Click += async delegate { await InstallFromFile(); };
            card.Controls.AddRange(new Control[] { title, text, install });
            return card;
        }

        // The buttons of a card have one width, so that they line up from card to card.
        const int ActionWidth = 108;

        // The Install button, or the mark of a plugin that is installed already.
        Control CatalogAction(CatalogEntry c)
        {
            if (c.Kind == "mod") return ModCatalogAction(c);
            PluginMetadata installed = plugins.FirstOrDefault(p => p.Id == c.Id);
            if (pendingInstalls.Any(x => x[3] == c.Id)) return L("Installs at the next start", false, true);
            StoreVersion best = BestVersion(c);
            if (installed != null) {
                // An installed plugin shows its state, an Update button when the Workshop has a newer version that this server can run,
                // and Uninstall. Update opens the window of the install: the version, what changed and what it can do.
                var row = new Panel { Tag = "panel" };
                var uninstall = new FlatButton("Uninstall") { Enabled = installed.Required != "1", Width = ActionWidth };
                string id = c.Id;
                uninstall.Click += async delegate { await UninstallPlugin(id); ReshowCatalog(c); };
                int left;
                if (c.Remote && best != null && NewerVersion(best.Version, installed.Version)) {
                    var update = new FlatButton("Update") { Glyph = "download", Location = new Point(0, 0), Width = ActionWidth };
                    update.Click += async delegate { await ChooseAndInstall(c); ReshowCatalog(c); };
                    row.Controls.Add(update);
                    left = update.Width;
                } else {
                    var done = L("✓ Installed", false, false);
                    done.Tag = "ok";
                    // The label has its own width with some room, so that a larger font or screen scale never cuts the text.
                    done.AutoSize = false;
                    done.Size = new Size(done.PreferredWidth + 14, done.PreferredHeight + 2);
                    done.Location = new Point(0, (uninstall.Height - done.Height) / 2 + 1);
                    row.Controls.Add(done);
                    left = done.Width;
                }
                uninstall.Location = new Point(left + 12, 0);
                row.Controls.Add(uninstall);
                row.Size = new Size(uninstall.Right, uninstall.Height);
                return row;
            }
            if (c.Remote) {
                var get = new FlatButton("Install") { Glyph = "download", Width = ActionWidth, Enabled = best != null };
                if (best == null) UI.Tips.SetToolTip(get, "No version of this plugin runs on this server.");
                get.Click += async delegate { await ChooseAndInstall(c); ReshowCatalog(c); };
                return get;
            }
            string package = CatalogPackage(c);
            var install = new FlatButton("Install") { Glyph = "download", Enabled = package != null, Width = ActionWidth };
            if (package == null) UI.Tips.SetToolTip(install, "The package file of this plugin is not on this computer.");
            install.Click += async delegate { await InstallPlugin(package); ReshowCatalog(c); };
            return install;
        }

        // The buttons of a mod of the Workshop. The folder of an installed mod has the id of the mod. Install and Update download the
        // package and open the card of the mod install. Uninstall asks first, like the Uninstall of the mod page.
        Control ModCatalogAction(CatalogEntry c)
        {
            OverRosaMod installed = overRosaMods.FirstOrDefault(m => string.Equals(m.Folder, c.Id, StringComparison.OrdinalIgnoreCase));
            StoreVersion best = BestVersion(c);
            if (installed == null) {
                var get = new FlatButton("Install") { Glyph = "download", Width = ActionWidth, Enabled = best != null };
                if (best == null) UI.Tips.SetToolTip(get, "No version of this mod runs on this server.");
                get.Click += async delegate { await InstallModFromStore(c); ReshowCatalog(c); };
                return get;
            }
            var row = new Panel { Tag = "panel" };
            var uninstall = new FlatButton("Uninstall") { Width = ActionWidth };
            OverRosaMod mod = installed;
            uninstall.Click += delegate { UninstallOverRosaMod(mod); ReshowCatalog(c); };
            int left;
            if (best != null && NewerVersion(best.Version, installed.Version)) {
                var update = new FlatButton("Update") { Glyph = "download", Location = new Point(0, 0), Width = ActionWidth };
                update.Click += async delegate { await InstallModFromStore(c); ReshowCatalog(c); };
                row.Controls.Add(update);
                left = update.Width;
            } else {
                var done = L("✓ Installed", false, false);
                done.Tag = "ok";
                done.AutoSize = false;
                done.Size = new Size(done.PreferredWidth + 14, done.PreferredHeight + 2);
                done.Location = new Point(0, (uninstall.Height - done.Height) / 2 + 1);
                row.Controls.Add(done);
                left = done.Width;
            }
            uninstall.Location = new Point(left + 12, 0);
            row.Controls.Add(uninstall);
            row.Size = new Size(uninstall.Right, uninstall.Height);
            return row;
        }

        // The small mark that tells a mod from a plugin in the Workshop list and on its page.
        static Label ModChip()
        {
            return new Label { Text = "Mod", AutoSize = true, Padding = new Padding(8, 3, 8, 3), Font = UI.F(9f, FontStyle.Regular), Tag = "chip" };
        }

        // The card or the page shows again, so that its button follows what was installed or uninstalled.
        void ReshowCatalog(CatalogEntry c)
        {
            if (IsDisposed || catalogList == null) return;
            if (catalogDetail.Visible) ShowCatalogDetail(c);
            else if (catalogList.Visible) RenderCatalog();
        }

        Control CatalogCard(CatalogEntry c)
        {
            var wrap = new Panel { Dock = DockStyle.Top, Height = 92, Padding = new Padding(0, 0, 0, 10) };
            var card = new Surface { Dock = DockStyle.Fill, Cursor = Cursors.Hand };
            var avatar = new Avatar(c.Name) { Location = new Point(16, 19), Picture = CatalogPicture(c.Icon) ?? PluginIcon(c.Id) };
            var name = L(c.Name, true, false);
            name.Font = UI.F(10.5f, FontStyle.Bold);
            name.Location = new Point(76, 10);
            var desc = L(c.Description.Length > 0 ? c.Description : "No description.", false, true);
            desc.AutoSize = false;
            desc.AutoEllipsis = true;
            desc.Size = new Size(420, 20);
            desc.Location = new Point(76, 54);
            var meta = L(ByLine(c.Author, ""), false, true);
            meta.Font = UI.F(9f, FontStyle.Regular);
            // The author stands halfway between the name and the description.
            meta.Location = new Point(76, 10 + name.PreferredHeight + (54 - 10 - name.PreferredHeight - meta.PreferredHeight) / 2);
            var parts = new List<Control> { avatar, name, desc, meta };
            // The version stands next to the seal, or next to the name when there is no seal.
            int after = 76 + name.PreferredWidth + 10;
            if (c.Source.Length > 0) {
                var chip = new Label { Text = c.Source, AutoSize = true, Padding = new Padding(8, 3, 8, 3), Font = UI.F(9f, FontStyle.Regular), Tag = "chip" };
                chip.Location = new Point(after, name.Top + (name.PreferredHeight - chip.PreferredSize.Height) / 2);
                parts.Add(chip);
                after += chip.PreferredSize.Width + 8;
            }
            if (c.Kind == "mod") {
                var mark = ModChip();
                mark.Location = new Point(after, name.Top + (name.PreferredHeight - mark.PreferredSize.Height) / 2);
                parts.Add(mark);
                after += mark.PreferredSize.Width + 8;
            }
            if (c.Version.Length > 0) {
                var version = L("v" + c.Version, false, true);
                version.Location = new Point(after, name.Top + (name.PreferredHeight - version.PreferredHeight) / 2);
                parts.Add(version);
            }
            card.Controls.AddRange(parts.ToArray());
            // A click on the card opens the page of the plugin.
            card.Click += delegate { ShowCatalogDetail(c); };
            foreach (Control part in parts) { part.Cursor = Cursors.Hand; part.Click += delegate { ShowCatalogDetail(c); }; }
            Control action = CatalogAction(c);
            card.Controls.Add(action);
            Action place = delegate { action.Location = new Point(card.Width - action.Width - 18, (card.Height - action.Height) / 2); };
            card.Resize += delegate { place(); };
            action.SizeChanged += delegate { place(); };
            wrap.Controls.Add(card);
            return wrap;
        }

        // The drawer of one mod. It has the layout of the plugin drawer: a header, the tabs Summary, Info and Settings.
        void RenderModDetail(OverRosaMod m)
        {
            if (pluginDetail == null) return;
            pluginDetail.SuspendLayout();
            pluginDetail.Controls.Clear();
            var flow = new FlowLayoutPanel { Dock = DockStyle.Top, AutoSize = true, FlowDirection = FlowDirection.TopDown, WrapContents = false, Width = 340, Padding = new Padding(0, 22, 0, 0), Tag = "panel" };
            var header = new Panel { Dock = DockStyle.Top, Height = 58, Tag = "panel" };
            var title = L(m.Name, true, false);
            title.Font = UI.F(13f, FontStyle.Bold);
            var sub = L("Mod", false, true);
            int block = title.PreferredHeight + sub.PreferredHeight + 2;
            int top = 6 + (44 - block) / 2;
            title.Location = new Point(56, top);
            sub.Location = new Point(56, top + title.PreferredHeight + 2);
            var version = L(m.Version, false, true);
            version.Location = new Point(56 + title.PreferredWidth + 8, top + title.PreferredHeight - version.PreferredHeight - 2);
            header.Controls.Add(new Avatar(m.Name) { Location = new Point(0, 6) });
            header.Controls.Add(title);
            header.Controls.Add(version);
            header.Controls.Add(sub);
            int tab = Math.Min(pluginTab, 2);
            if (tab == 0) ModSummaryTab(flow, m);
            else if (tab == 1) ModInfoTab(flow, m);
            else ModSettingsTab(flow, m);
            pluginDetail.Controls.Add(flow);
            var strip = new RuledPanel { Dock = DockStyle.Top, Height = 38, Tag = "panel" };
            string[] tabNames = { "Summary", "Info", "Settings" };
            for (int i = tabNames.Length - 1; i >= 0; i--) {
                var label = new TabLabel(tabNames[i]) { Quiet = true, Selected = i == tab };
                int index = i;
                label.Click += delegate { pluginTab = index; RenderPluginDetail(); };
                strip.Controls.Add(label);
            }
            pluginDetail.Controls.Add(strip);
            pluginDetail.Controls.Add(header);
            Skin.Apply(pluginDetail);
            pluginDetail.ResumeLayout();
        }

        // The words of the Status line: the state, and the change that waits for a restart.
        string ModStatusText(OverRosaMod m)
        {
            string[] state = ModChange(m, true), mark = ModChange(m, false);
            if (state != null && state[0] == "remove") return "Restart Required. The folder is deleted at the next start of the server.";
            if (state != null) return "Restart Required. The mod is " + (state[0] == "on" ? "enabled" : "disabled") + " at the next start of the server.";
            if (mark != null) return "Restart Required. The Skippable setting changes at the next start of the server.";
            if (freshMods.Contains(m.Folder)) return "Restart Required. The server lists the mod at its next start.";
            return m.Enabled ? "On" : "Off";
        }

        void ModSummaryTab(FlowLayoutPanel flow, OverRosaMod m)
        {
            var d = L(m.Description.Length > 0 ? m.Description : "This mod has no description.", false, m.Description.Length == 0);
            d.MaximumSize = new Size(330, 0);
            d.Margin = new Padding(0, 0, 0, 12);
            flow.Controls.Add(d);
            // On and Off already show in the table and on the button. The line stays for a change that waits for a restart.
            string status = ModStatusText(m);
            if (status != "On" && status != "Off") {
                var state = L(status, false, true);
                state.MaximumSize = new Size(330, 0);
                state.Margin = new Padding(0, 0, 0, 12);
                flow.Controls.Add(state);
            }
            if (m.Map) {
                var n = L("This mod replaces the map. A player cannot join without it.", false, false);
                n.MaximumSize = new Size(330, 0);
                n.Tag = "warn";
                n.Margin = new Padding(0, 0, 0, 12);
                flow.Controls.Add(n);
            }
            var rule = new Panel { Width = 340, Height = 1, Tag = "line", Margin = new Padding(0, 4, 0, 14) };
            flow.Controls.Add(rule);
            // Two equal columns, like the buttons of a plugin.
            bool waits = ModChange(m) != null;
            var acts = new TableLayoutPanel { AutoSize = true, ColumnCount = 3, RowCount = 3, Tag = "panel", Margin = new Padding(0) };
            acts.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 166));
            acts.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 8));
            acts.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 166));
            acts.RowStyles.Add(new RowStyle(SizeType.Absolute, 34));
            acts.RowStyles.Add(new RowStyle(SizeType.Absolute, 8));
            acts.RowStyles.Add(new RowStyle(SizeType.Absolute, 34));
            var toggle = new FlatButton(ModWillBeOn(m) ? "Disable" : "Enable") { Width = 166, Margin = new Padding(0) };
            toggle.Click += delegate { ToggleOverRosaMod(m); };
            var remove = new FlatButton("Uninstall…") { Kind = "danger", Width = 166, Margin = new Padding(0) };
            remove.Click += delegate { UninstallOverRosaMod(m); };
            // A map, or Require All Mods, fixes the answer, so the button stays off.
            bool skippable = ModSkippable(m);
            var skip = new FlatButton(skippable ? "Make Unskippable" : "Make Skippable") { Width = 166, Margin = new Padding(0), Enabled = !m.Locked };
            if (m.Locked) UI.Tips.SetToolTip(skip, "Fixed by " + m.Why + ".");
            skip.Click += delegate { RequestModChange(m, skippable ? "required" : "optional"); };
            acts.Controls.Add(toggle, 0, 0);
            acts.Controls.Add(remove, 2, 0);
            acts.Controls.Add(skip, 0, 2);
            if (waits) {
                var cancel = new FlatButton("Cancel the Change") { Width = 166, Margin = new Padding(0) };
                cancel.Click += delegate {
                    modChanges.RemoveAll(c => string.Equals(c[1], m.Folder, StringComparison.OrdinalIgnoreCase));
                    SaveModChanges();
                    RebuildPlugins();
                };
                acts.Controls.Add(cancel, 2, 2);
            }
            flow.Controls.Add(acts);
        }

        void ModInfoTab(FlowLayoutPanel flow, OverRosaMod m)
        {
            ModContentInfo content = CachedModContent(m) ?? ModContent(ModDirectory(m));
            string risk = ContentRisk(content);
            InfoTable(flow, new[] {
                new[] { "ID", m.Id }, new[] { "Version", m.Version.Length > 0 ? m.Version : "Not stated" },
                new[] { "Author", m.Author.Length > 0 ? m.Author : "Not stated" },
                new[] { "Risk", ModRiskText(risk) },
                new[] { "Folder", m.Folder }, new[] { "Source", m.Address },
                new[] { "Skippable", ModSkippableText(m) } }, content.Dangerous ? new[] { 3 } : new int[0]);
            var rows = new List<string[]> { new[] { "Scope", content.Scope.Length > 0 ? content.Scope : "None" } };
            if (content.Other.Length > 0) rows.Add(new[] { "Other", content.Other });
            var permissions = new List<Permission>();
            if (content.Scope.Length > 0 || content.Other.Length > 0)
                permissions.Add(new Permission("files", "Files", "Replace Game Files", "Replace files of the game with files of the mod."));
            PermissionsSection(flow, rows.ToArray(), permissions, content.Dangerous ? new[] { 1 } : new int[0]);
        }

        // A mod has no settings of its own. The Skippable button stands in the Summary tab.
        void ModSettingsTab(FlowLayoutPanel flow, OverRosaMod m)
        {
            flow.Controls.Add(L("This mod has no settings.", false, true));
        }

        // The page of one plugin: icon, author, description, a large picture and a row of small ones, like a mod site.
        void ShowCatalogDetail(CatalogEntry c)
        {
            // The large pictures of a Workshop plugin load once. The page shows again when they arrive.
            if (c.Remote && c.Images.Any(p => !System.IO.File.Exists(p)) && storeImagesAsked.Add(c.Id)) { var fetch = FetchStoreImages(c); }
            catalogBar.Visible = false;
            catalogList.Visible = false;
            catalogDetail.SuspendLayout();
            catalogDetail.Controls.Clear();
            var back = new FlatButton("Back") { Location = new Point(0, 4) };
            back.Click += delegate { RenderCatalog(); };
            var avatar = new Avatar(c.Name, 72) { Location = new Point(0, 48), Picture = CatalogPicture(c.Icon) ?? PluginIcon(c.Id) };
            var name = L(c.Name, true, false);
            name.Font = UI.F(16f, FontStyle.Bold);
            name.Location = new Point(88, 50);
            var meta = L(ByLine(c.Author, ""), false, true);
            meta.Location = new Point(88, 86);
            var parts = new List<Control> { back, avatar, name, meta };
            int after = 88 + name.PreferredWidth + 12;
            if (c.Source.Length > 0) {
                var chip = new Label { Text = c.Source, AutoSize = true, Padding = new Padding(8, 3, 8, 3), Font = UI.F(9f, FontStyle.Regular), Tag = "chip" };
                chip.Location = new Point(after, 56);
                parts.Add(chip);
                after += chip.PreferredSize.Width + 8;
            }
            if (c.Kind == "mod") {
                var mark = ModChip();
                mark.Location = new Point(after, 56);
                parts.Add(mark);
                after += mark.PreferredSize.Width + 8;
            }
            if (c.Version.Length > 0) {
                var version = L("v" + c.Version, false, true);
                version.Location = new Point(after, 59);
                parts.Add(version);
            }
            var desc = L(c.Description.Length > 0 ? c.Description : "No description.", false, c.Description.Length == 0);
            desc.MaximumSize = new Size(720, 0);
            desc.Location = new Point(0, 140);
            parts.Add(desc);
            int y = 140 + desc.PreferredSize.Height + 20;
            var pictures = new List<Image>();
            foreach (string given in c.Images) { Image picture = CatalogPicture(given); if (picture != null) pictures.Add(picture); }
            if (pictures.Count == 0) {
                var none = L("This " + c.Kind + " has no pictures.", false, true);
                none.Location = new Point(0, y);
                parts.Add(none);
            } else {
                var big = new ImageBox { Location = new Point(0, y), Size = new Size(640, 360), Picture = pictures[0] };
                parts.Add(big);
                var thumbs = new List<Thumb>();
                for (int i = 0; i < pictures.Count; i++) {
                    var thumb = new Thumb { Picture = pictures[i], Selected = i == 0, Location = new Point(i * 120, y + 372) };
                    thumb.Click += delegate
                    {
                        big.Picture = thumb.Picture;
                        foreach (Thumb other in thumbs) { other.Selected = other == thumb; other.Invalidate(); }
                        big.Invalidate();
                    };
                    thumbs.Add(thumb);
                    parts.Add(thumb);
                }
            }
            catalogDetail.Controls.AddRange(parts.ToArray());
            Control action = CatalogAction(c);
            catalogDetail.Controls.Add(action);
            Action place = delegate { action.Location = new Point(Math.Max(400, catalogDetail.ClientSize.Width - action.Width - 8), 62); };
            catalogDetail.Resize += delegate { place(); };
            action.SizeChanged += delegate { place(); };
            place();
            Skin.Apply(catalogDetail);
            catalogDetail.Visible = true;
            catalogDetail.ResumeLayout();
        }

        Control PluginsPage()
        {
            var page = new Panel();
            var bar = new Panel { Dock = DockStyle.Top, Height = 46 };
            var buttons = new FlowLayoutPanel { Dock = DockStyle.Right, AutoSize = true, WrapContents = false, FlowDirection = FlowDirection.RightToLeft, Padding = new Padding(0, 6, 0, 0) };
            var refresh = new FlatButton("Refresh") { Margin = new Padding(0), Glyph = "refresh" };
            installButton = new FlatButton(InstallLabel()) { Glyph = "download" };
            var folder = new FlatButton("New Folder…") { Glyph = "folder-plus" };
            refresh.Click += async delegate { await RefreshPlugins(); };
            installButton.Click += async delegate { await InstallFromFile(); };
            folder.Click += delegate { NewFolder(null); };
            buttons.Controls.Add(refresh);
            buttons.Controls.Add(installButton);
            buttons.Controls.Add(folder);
            LoadFolders();
            pluginSearch = new SearchBox(260) { Location = new Point(0, 6), Height = 34 };
            pluginSearch.TextChanged += delegate { RebuildPlugins(); };
            // The kind filter shows only with OverRosa compatibility on, when the table holds plugins and mods.
            pluginKind = new Dropdown(130) { Location = new Point(272, 6), Height = 34, Visible = overRosaMode, AccessibleName = "Show" };
            pluginKind.Items.AddRange(new object[] { "All", "Plugins", "Mods" });
            pluginKind.SelectedIndex = Math.Min(Math.Max(kindFilter, 0), 2);
            pluginKind.SelectedIndexChanged += delegate { kindFilter = pluginKind.SelectedIndex; RebuildPlugins(); };
            bar.Controls.Add(buttons);
            bar.Controls.Add(pluginSearch);
            bar.Controls.Add(pluginKind);

            pluginDetail = new Panel { Dock = DockStyle.Right, Width = 380, Padding = new Padding(16), Tag = "panel", AutoScroll = true };
            var gap = new Panel { Dock = DockStyle.Right, Width = 12 };
            pluginGrid = Table();
            pluginGrid.Columns.Add("n", "Name");
            pluginGrid.Columns.Add("v", "Version");
            pluginGrid.Columns.Add("s", "Status");
            pluginGrid.Columns.Add("r", "Risk");
            pluginGrid.Columns.Add("src", "Source");
            pluginGrid.Columns.Add("au", "Author");
            pluginGrid.Columns.Add("o", "");
            pluginGrid.Columns[0].FillWeight = 170;
            pluginGrid.Columns[1].FillWeight = 70;
            pluginGrid.Columns[2].FillWeight = 120;
            pluginGrid.Columns[3].FillWeight = 100;
            pluginGrid.Columns[4].FillWeight = 80;
            pluginGrid.Columns[5].FillWeight = 80;
            pluginGrid.Columns[6].AutoSizeMode = DataGridViewAutoSizeColumnMode.None;
            pluginGrid.Columns[6].Width = 72;
            // The switch stands at the left of the row. The column keeps its index, so the code that reads it does not change.
            pluginGrid.Columns[6].DisplayIndex = 0;
            // The Skippable column tells if a player can join without a mod. A plugin has no such mark.
            pluginGrid.Columns.Add("sk", "Skippable");
            pluginGrid.Columns[7].FillWeight = 85;
            pluginGrid.Columns[7].DisplayIndex = 5;
            // An icon before the name tells a plugin from a mod.
            pluginGrid.Columns[0].DefaultCellStyle.Padding = new Padding(KindIconRoom, 0, 0, 0);
            foreach (DataGridViewColumn col in pluginGrid.Columns) col.SortMode = DataGridViewColumnSortMode.Programmatic;
            // The columns the user hid stay hidden. The setting holds the numbers of the hidden columns.
            // The Skippable column is new: it starts hidden for the users that saved their columns before.
            string hiddenSetting = settings.Get("plugin_hidden", "3,4,5,7");
            if (settings.Get("plugin_skippable_seen", "0") != "1") {
                if (!("," + hiddenSetting + ",").Contains(",7,")) hiddenSetting = hiddenSetting.Length > 0 ? hiddenSetting + ",7" : "7";
                settings.Set("plugin_hidden", hiddenSetting);
                settings.Set("plugin_skippable_seen", "1");
                settings.Save();
            }
            string hidden = "," + hiddenSetting + ",";
            foreach (int i in TableColumns) pluginGrid.Columns[i].Visible = !hidden.Contains("," + i + ",");
            pluginGrid.ColumnHeaderMouseClick += delegate (object s, DataGridViewCellMouseEventArgs e)
            {
                if (e.Button == MouseButtons.Left)
                {
                    if (!SortableColumn(e.ColumnIndex)) return;
                    // A third click on the same title gives back the order of the user.
                    if (sortColumn == e.ColumnIndex && !sortAscending) sortColumn = -1;
                    else {
                        sortAscending = sortColumn == e.ColumnIndex ? !sortAscending : true;
                        sortColumn = e.ColumnIndex;
                    }
                    RebuildPlugins();
                    return;
                }
                PluginColumnMenu(e.ColumnIndex);
            };
            pluginGrid.CellPainting += PaintPluginCell;
            // Drag a plugin into a folder, out of it or to another place. Drag a folder to change the order of the folders.
            pluginGrid.MouseDown += TableMouseDown;
            pluginGrid.MouseMove += TableMouseMove;
            pluginGrid.DragOver += TableDragOver;
            pluginGrid.DragDrop += TableDragDrop;
            pluginGrid.Paint += PaintDrop;
            pluginGrid.AccessibleName = "Plugins";
            // Space turns the chosen plugin on or off, like the switch in the last column. On a folder row it opens or closes the folder.
            pluginGrid.KeyDown += delegate (object s, KeyEventArgs e)
            {
                FolderRow folderRow = CurrentFolderRow();
                if (folderRow != null) { if (FolderKey(folderRow, e.KeyCode)) e.Handled = true; return; }
                if (e.KeyCode != Keys.Space) return;
                var mod = pluginGrid.CurrentRow == null ? null : pluginGrid.CurrentRow.Tag as OverRosaMod;
                if (mod != null) { ToggleOverRosaMod(mod); e.Handled = true; return; }
                if (selectedPluginId == null) return;
                PluginMetadata chosen = FindPlugin(selectedPluginId);
                if (chosen != null) ToggleFromTable(chosen);
                e.Handled = true;
            };
            pluginGrid.CellClick += delegate (object s, DataGridViewCellEventArgs e)
            {
                if (e.RowIndex < 0) return;
                var m = pluginGrid.Rows[e.RowIndex].Tag as OverRosaMod;
                if (m != null) {
                    selectedPluginId = null;
                    selectedMod = m;
                    if (e.ColumnIndex == 6) ToggleOverRosaMod(m);
                    else RenderModDetail(m);
                    return;
                }
                var p = pluginGrid.Rows[e.RowIndex].Tag as PluginMetadata;
                if (p == null) return;
                selectedPluginId = p.Id;
                selectedMod = null;
                if (e.ColumnIndex == 6) ToggleFromTable(p);
                else RenderPluginDetail();
            };
            pluginGrid.CellMouseClick += delegate (object s, DataGridViewCellMouseEventArgs e)
            {
                if (e.RowIndex < 0) return;
                // A click on a folder row opens or closes the folder. A right click shows its menu.
                var folderRow = pluginGrid.Rows[e.RowIndex].Tag as FolderRow;
                if (folderRow != null) {
                    // A click on the switch turns every item of the folder on or off. Anywhere else it opens or closes the folder.
                    if (e.Button == MouseButtons.Left && e.ColumnIndex == 6 && e.X >= SwitchGutter - 4 && e.X <= SwitchGutter + 40) { var go = ToggleFolder(folderRow.Name); }
                    else if (e.Button == MouseButtons.Left) SetFolderOpen(folderRow.Name, !folderRow.Open);
                    else if (e.Button == MouseButtons.Right) { pluginGrid.CurrentCell = pluginGrid.Rows[e.RowIndex].Cells[0]; FolderMenu(folderRow); }
                    return;
                }
                if (e.Button != MouseButtons.Right) return;
                var rowMod = pluginGrid.Rows[e.RowIndex].Tag as OverRosaMod;
                if (rowMod != null) {
                    pluginGrid.CurrentCell = pluginGrid.Rows[e.RowIndex].Cells[0];
                    ModRowMenu(rowMod);
                    return;
                }
                var p = pluginGrid.Rows[e.RowIndex].Tag as PluginMetadata;
                if (p == null) return;
                selectedPluginId = p.Id;
                pluginGrid.CurrentCell = pluginGrid.Rows[e.RowIndex].Cells[0];
                RenderPluginDetail();
                PluginRowMenu(p);
            };
            pluginGrid.SelectionChanged += delegate
            {
                if (rebuilding) return;
                var mod = pluginGrid.CurrentRow == null ? null : pluginGrid.CurrentRow.Tag as OverRosaMod;
                if (mod != null) { selectedPluginId = null; selectedMod = mod; RenderModDetail(mod); return; }
                var p = pluginGrid.CurrentRow == null ? null : pluginGrid.CurrentRow.Tag as PluginMetadata;
                if (p != null && p.Id != selectedPluginId) { selectedPluginId = p.Id; selectedMod = null; pluginTab = Math.Min(pluginTab, 2); RenderPluginDetail(); }
            };
            page.Controls.Add(pluginGrid);
            page.Controls.Add(gap);
            page.Controls.Add(pluginDetail);
            page.Controls.Add(bar);
            bar.SendToBack();
            pluginGrid.BringToFront();
            return page;
        }

        // Right click on a header: choose the columns and the order, like in Windows Explorer.
        void PluginColumnMenu(int clicked)
        {
            var menu = Dropdown.Menu();
            menu.ShowCheckMargin = true;
            foreach (int i in TableColumns) {
                var col = pluginGrid.Columns[i];
                var item = new ToolStripMenuItem(col.HeaderText) { Checked = col.Visible, ForeColor = UI.T.Fg, Padding = new Padding(2, 4, 2, 4) };
                item.Click += delegate
                {
                    col.Visible = !col.Visible;
                    var hiddenNow = new List<string>();
                    foreach (int k in TableColumns) if (!pluginGrid.Columns[k].Visible) hiddenNow.Add(k.ToString());
                    settings.Set("plugin_hidden", string.Join(",", hiddenNow.ToArray()));
                    settings.Save();
                };
                menu.Items.Add(item);
            }
            if (SortableColumn(clicked)) {
                menu.Items.Add(new ToolStripSeparator());
                var up = new ToolStripMenuItem("Sort ascending") { ForeColor = UI.T.Fg, Padding = new Padding(2, 4, 2, 4) };
                var down = new ToolStripMenuItem("Sort descending") { ForeColor = UI.T.Fg, Padding = new Padding(2, 4, 2, 4) };
                up.Click += delegate { sortColumn = clicked; sortAscending = true; RebuildPlugins(); };
                down.Click += delegate { sortColumn = clicked; sortAscending = false; RebuildPlugins(); };
                menu.Items.Add(up);
                menu.Items.Add(down);
                // The order that the user made by dragging the rows.
                var custom = new ToolStripMenuItem("My order") { Checked = sortColumn < 0, ForeColor = UI.T.Fg, Padding = new Padding(2, 4, 2, 4) };
                custom.Click += delegate { sortColumn = -1; RebuildPlugins(); };
                menu.Items.Add(custom);
            }
            menu.Show(Cursor.Position);
        }

        // Right click on a plugin: the same actions as the switch and the Summary tab.
        void PluginRowMenu(PluginMetadata p)
        {
            var menu = Dropdown.Menu();
            string id = p.Id;
            var toggle = new ToolStripMenuItem(p.State == "disabled" ? "Enable" : "Disable") { ForeColor = UI.T.Fg, Padding = new Padding(2, 4, 2, 4) };
            var review = new ToolStripMenuItem("Review approval…") { ForeColor = UI.T.Fg, Padding = new Padding(2, 4, 2, 4) };
            var copy = new ToolStripMenuItem("Copy ID") { ForeColor = UI.T.Fg, Padding = new Padding(2, 4, 2, 4) };
            toggle.Click += delegate { ToggleFromTable(p); };
            review.Click += async delegate { await ApprovePlugin(id); };
            copy.Click += delegate { Clipboard.SetText(id); message.Text = "Copied: " + id; };
            var uninstall = new ToolStripMenuItem("Uninstall…") { ForeColor = UI.T.Fg, Padding = new Padding(2, 4, 2, 4) };
            uninstall.Click += async delegate { await UninstallPlugin(id); };
            menu.Items.Add(toggle);
            menu.Items.Add(review);
            menu.Items.Add(MoveMenu(p.Id, menu));
            menu.Items.Add(new ToolStripSeparator());
            menu.Items.Add(copy);
            menu.Items.Add(uninstall);
            menu.Show(Cursor.Position);
        }

        // The ids of the installed plugins that name this id in `dependencies=`. They need it, so it must stay.
        internal static string PluginNeededBy(string serverFolder, string id)
        {
            var users = new List<string>();
            string root = Path.Combine(serverFolder, "plugins");
            if (!Directory.Exists(root)) return "";
            foreach (string dir in Directory.GetDirectories(root)) {
                string other = Path.GetFileName(dir), ini = Path.Combine(dir, "plugin.ini");
                if (other == id || !System.IO.File.Exists(ini) || new FileInfo(ini).Length > 65536) continue;
                Match m = Regex.Match(System.IO.File.ReadAllText(ini, Encoding.ASCII), @"(?m)^dependencies=(.*)$");
                if (m.Success && m.Groups[1].Value.Split(',').Any(d => d.Split('@')[0].Trim() == id)) users.Add(other);
            }
            return string.Join(", ", users.ToArray());
        }

        // A key=value line of an ini file goes away. The other lines stay as they are.
        static void RemoveIniKey(string path, string key)
        {
            if (!System.IO.File.Exists(path)) return;
            string text = System.IO.File.ReadAllText(path, Encoding.Default);
            string[] lines = text.Replace("\r\n", "\n").Split('\n');
            string[] kept = lines.Where(l => !l.StartsWith(key + "=", StringComparison.Ordinal)).ToArray();
            if (kept.Length != lines.Length) System.IO.File.WriteAllText(path, string.Join("\r\n", kept), Encoding.Default);
        }

        // Uninstalls a plugin: it deletes its folder, its line in plugins.ini and its approvals. The data of the plugin in user\plugins stays.
        internal static void UninstallPluginFiles(string serverFolder, string id)
        {
            if (!PluginId(id)) throw new IOException("The identifier of the plugin is not valid.");
            string root = Path.GetFullPath(Path.Combine(serverFolder, "plugins"));
            string dir = Path.GetFullPath(Path.Combine(root, id));
            if (!dir.StartsWith(root + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase)) throw new IOException("The folder is outside the plugins folder.");
            if (Directory.Exists(dir)) {
                if ((new DirectoryInfo(dir).Attributes & FileAttributes.ReparsePoint) != 0) throw new IOException("The plugin folder is a link.");
                Directory.Delete(dir, true);
            }
            RemoveIniKey(Path.Combine(root, "plugins.ini"), id);
            RemoveIniKey(Path.Combine(serverFolder, "user", "plugins", "approvals.ini"), id);
            RemoveIniKey(Path.Combine(serverFolder, "user", "plugins", "native-approvals.ini"), id);
        }

        async Task UninstallPlugin(string id)
        {
            if (pluginBusy || updating) return;
            id = PluginActionId(id);
            if (id == null) return;
            if (server != null) { message.Text = "Stop the server before you uninstall a plugin."; return; }
            PluginMetadata p = FindPlugin(id);
            string name = p != null ? p.DisplayName : id;
            if (p != null && p.Required == "1") { message.Text = name + " is required. It cannot be uninstalled."; return; }
            string selectedFolder = folder;
            string needed = PluginNeededBy(selectedFolder, id);
            if (needed.Length > 0) { message.Text = name + " is needed by " + needed + ". Uninstall that plugin first."; return; }
            if (MessageBox.Show(this, "Uninstall " + name + "? Its folder and its approval are deleted. The data that it saved stays.",
                AppTitle, MessageBoxButtons.YesNo, MessageBoxIcon.Warning) != DialogResult.Yes) return;
            pluginBusy = true; SetState(serverState);
            try {
                await Task.Run(() => UninstallPluginFiles(selectedFolder, id));
                message.Text = name + " is uninstalled.";
            } catch (Exception ex) { message.Text = "Cannot uninstall the plugin: " + ex.Message; }
            finally { pluginBusy = false; SetState(serverState); }
            await RefreshPlugins();
        }

        void ToggleFromTable(PluginMetadata p)
        {
            if (p.Required == "1") { message.Text = p.DisplayName + " is required. It cannot be turned off."; return; }
            ChangePlugin(p.Id, p.State == "disabled").ContinueWith(t => { });
        }

        // The name cell: the usual cell with the icon of the kind (plugin or mod) in the room at its left.
        void PaintKindCell(DataGridViewCellPaintingEventArgs e, string icon)
        {
            e.Paint(e.ClipBounds, DataGridViewPaintParts.All);
            Icons.Draw(e.Graphics, icon, e.CellBounds.X + 8, e.CellBounds.Y + (e.CellBounds.Height - 16) / 2, UI.T.Muted);
            e.Handled = true;
        }

        void PaintPluginCell(object s, DataGridViewCellPaintingEventArgs e)
        {
            if (e.RowIndex < 0) return;
            var folderRow = pluginGrid.Rows[e.RowIndex].Tag as FolderRow;
            if (folderRow != null) { PaintFolderCell(e, folderRow); return; }
            object tag = pluginGrid.Rows[e.RowIndex].Tag;
            var mod = tag as OverRosaMod;
            var p = tag as PluginMetadata;
            if (mod == null && p == null) return;
            // An item in an open folder takes the tint of the folder. In the switch column the line of the folder pushes the switch right.
            string key = KeyOf(tag);
            int switchLeft = PaintMemberCell(e, key);
            if (e.ColumnIndex == 0) { PaintKindCell(e, mod != null ? "mod" : "plugin"); return; }
            if (e.ColumnIndex != 2 && e.ColumnIndex != 3 && e.ColumnIndex != 6) return;
            // A mod whose risk is not known yet (the scan is running) shows no pill.
            string level = mod != null ? ModRisk(mod) : RiskOf(p);
            if (e.ColumnIndex == 3 && level == null) return;
            if (e.ColumnIndex != 6 || key == null || !folderMembers.Contains(key))
                e.Paint(e.ClipBounds, DataGridViewPaintParts.Background | DataGridViewPaintParts.SelectionBackground | DataGridViewPaintParts.Border);
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            int my = e.CellBounds.Y + e.CellBounds.Height / 2;
            if (e.ColumnIndex == 2) {
                string state = mod == null ? p.State : ModWaits(mod) ? "restart" : mod.Enabled ? "active" : "disabled";
                using (var b = new SolidBrush(StateColor(state))) g.FillEllipse(b, e.CellBounds.X + 6, my - 4, 8, 8);
                TextRenderer.DrawText(g, mod == null ? StateLabel(p) : ModStateLabel(mod), UI.F(9.5f, FontStyle.Regular), new Rectangle(e.CellBounds.X + 20, e.CellBounds.Y, e.CellBounds.Width - 20, e.CellBounds.Height),
                    UI.T.Fg, TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding | TextFormatFlags.EndEllipsis);
            } else if (e.ColumnIndex == 3) {
                string risk = mod != null ? ModRiskText(level) : RiskText(level);
                Color rc = RiskColor(level);
                var rf = UI.F(9f, FontStyle.Regular);
                int rw = TextRenderer.MeasureText(g, risk, rf, new Size(999, 30), TextFormatFlags.NoPadding).Width + 20;
                var pill = new Rectangle(e.CellBounds.X + 6, my - 11, rw, 22);
                using (var path = UI.Round(pill, UI.Radius)) using (var b = new SolidBrush(Icons.Blend(UI.T.Panel, rc, 0.16))) g.FillPath(b, path);
                TextRenderer.DrawText(g, risk, rf, pill, rc, TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding);
            } else if (e.ColumnIndex == 6) {
                Switch.Draw(g, new Rectangle(e.CellBounds.X + switchLeft, e.CellBounds.Y + (e.CellBounds.Height - 20) / 2, 36, 20), mod != null ? ModWillBeOn(mod) : p.State != "disabled");
            }
            e.Handled = true;
        }

        // ------------------------------------------------------------ detail panel

        void RenderPluginDetail()
        {
            if (pluginDetail == null) return;
            if (selectedMod != null) { RenderModDetail(selectedMod); return; }
            var p = selectedPluginId == null ? null : FindPlugin(selectedPluginId);
            pluginDetail.SuspendLayout();
            pluginDetail.Controls.Clear();
            if (p == null) {
                var none = L("No plugin selected.", false, true);
                none.Location = new Point(16, 16);
                pluginDetail.Controls.Add(none);
                Skin.Apply(pluginDetail);
                pluginDetail.ResumeLayout();
                return;
            }
            var flow = new FlowLayoutPanel { Dock = DockStyle.Top, AutoSize = true, FlowDirection = FlowDirection.TopDown, WrapContents = false, Width = 340, Padding = new Padding(0, 22, 0, 0), Tag = "panel" };
            var header = new Panel { Dock = DockStyle.Top, Height = 58, Tag = "panel" };
            var title = L(p.DisplayName, true, false);
            title.Font = UI.F(13f, FontStyle.Bold);
            var sub = L(ByLine(AuthorOf(p), ""), false, true);
            // The name, and the author under it when there is one, stand as one block at the middle of the icon.
            int block = title.PreferredHeight + (sub.Text.Length > 0 ? sub.PreferredHeight + 2 : 0);
            int top = 6 + (44 - block) / 2;
            title.Location = new Point(56, top);
            sub.Location = new Point(56, top + title.PreferredHeight + 2);
            // The version stands at the right of the name.
            var version = L(p.Version, false, true);
            version.Location = new Point(56 + title.PreferredWidth + 8, top + title.PreferredHeight - version.PreferredHeight - 2);
            header.Controls.Add(new Avatar(p.DisplayName) { Location = new Point(0, 6), Picture = PluginIcon(p.Id) });
            header.Controls.Add(title);
            header.Controls.Add(version);
            header.Controls.Add(sub);
            if (pluginTab == 0) SummaryTab(flow, p);
            else if (pluginTab == 1) InfoTab(flow, p);
            else SettingsTab(flow, p);
            pluginDetail.Controls.Add(flow);
            var strip = new RuledPanel { Dock = DockStyle.Top, Height = 38, Tag = "panel" };
            string[] tabNames = { "Summary", "Info", "Settings" };
            for (int i = tabNames.Length - 1; i >= 0; i--) {
                var tab = new TabLabel(tabNames[i]) { Quiet = true, Selected = i == pluginTab };
                int index = i;
                tab.Click += delegate { pluginTab = index; RenderPluginDetail(); };
                strip.Controls.Add(tab);
            }
            pluginDetail.Controls.Add(strip);
            pluginDetail.Controls.Add(header);
            Skin.Apply(pluginDetail);
            pluginDetail.ResumeLayout();
        }

        void SummaryTab(FlowLayoutPanel flow, PluginMetadata p)
        {
            var d = L(p.Description.Length > 0 ? p.Description : "This plugin has no description.", false, p.Description.Length == 0);
            d.MaximumSize = new Size(330, 0);
            d.Margin = new Padding(0, 0, 0, 12);
            flow.Controls.Add(d);
            // A plain On or Off shows in the table. The line stays for Error, Approval Needed, a restart or a reason.
            bool plain = (p.State == "active" || p.State == "ready" || p.State == "disabled") && p.Reason.Length == 0;
            if (!plain) {
                var state = L(StateLabel(p) + (p.Reason.Length > 0 ? ". " + p.Reason : ""), false, true);
                state.MaximumSize = new Size(330, 0);
                state.Margin = new Padding(0, 0, 0, 12);
                flow.Controls.Add(state);
            }
            if (p.State == "restart") {
                var restart = new FlatButton("Restart server") { Glyph = "restart", Enabled = server != null && !stopping, Margin = new Padding(0, 0, 0, 12) };
                restart.Width = 340;
                restart.Click += async delegate { if (server != null && await StopServer()) StartServer(); };
                flow.Controls.Add(restart);
            }
            if (RiskOf(p) == "highest") {
                var n = L("This plugin has full access to the server. It can read private data. It can freeze or crash the server.", false, false);
                n.MaximumSize = new Size(330, 0);
                n.Tag = "warn";
                n.Margin = new Padding(0, 0, 0, 12);
                flow.Controls.Add(n);
            }
            // Two equal columns. Update and Change Version share a row. Review approval and Uninstall stand in the next row.
            var rule = new Panel { Width = 340, Height = 1, Tag = "line", Margin = new Padding(0, 4, 0, 14) };
            flow.Controls.Add(rule);
            var acts = new TableLayoutPanel { AutoSize = true, ColumnCount = 3, RowCount = 3, Tag = "panel", Margin = new Padding(0) };
            acts.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 166));
            acts.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 8));
            acts.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 166));
            acts.RowStyles.Add(new RowStyle(SizeType.Absolute, 34));
            acts.RowStyles.Add(new RowStyle(SizeType.Absolute, 8));
            acts.RowStyles.Add(new RowStyle(SizeType.Absolute, 34));
            // Update is on only when the Workshop offers a newer version that this server can run.
            CatalogEntry store = storeEntries.FirstOrDefault(e => e.Id == p.Id && e.Remote);
            var update = new FlatButton("Update…") { Width = 166, Margin = new Padding(0), Enabled = UpdateFor(p) != null };
            if (!update.Enabled) UI.Tips.SetToolTip(update, "No update. This is the newest version that this server can run.");
            update.Click += async delegate { if (store != null) await ChooseAndInstall(store); };
            var review = new FlatButton("Review approval…") { Width = 166, Margin = new Padding(0) };
            string id = p.Id;
            review.Click += async delegate { await ApprovePlugin(id); };
            var remove = new FlatButton("Uninstall…") { Kind = "danger", Width = 166, Margin = new Padding(0), Enabled = p.Required != "1" };
            remove.Click += async delegate { await UninstallPlugin(id); };
            acts.Controls.Add(update, 0, 0);
            acts.Controls.Add(review, 0, 2);
            acts.Controls.Add(remove, 2, 2);
            // Change Version opens the window of the install with the versions that this server can run.
            var change = new FlatButton("Change Version…") { Width = 166, Margin = new Padding(0), Enabled = store != null && OtherVersions(store, p.Version) > 0 };
            if (!change.Enabled) UI.Tips.SetToolTip(change, "The Workshop has no other version of this plugin that this server can run.");
            change.Click += async delegate { if (store != null) await ChooseAndInstall(store); };
            acts.Controls.Add(change, 2, 0);
            flow.Controls.Add(acts);
        }

        void InfoTab(FlowLayoutPanel flow, PluginMetadata p)
        {
            InfoTable(flow, new[] {
                new[] { "ID", p.Id }, new[] { "Version", p.Version }, new[] { "Author", AuthorOf(p).Length > 0 ? AuthorOf(p) : "Not stated" },
                new[] { "Runtime", Capital(p.Runtime) }, new[] { "Risk", RiskText(RiskOf(p)) }, new[] { "Required", p.Required == "1" ? "Yes" : "No" } });
            var permissions = new List<Permission>();
            var keys = new HashSet<string>(p.Capabilities.Split(new[] { ',' }, StringSplitOptions.RemoveEmptyEntries));
            foreach (var known in Permissions) if (keys.Remove(known.Key)) permissions.Add(known);
            foreach (string unknown in keys) permissions.Add(PermissionOf(unknown));
            if (p.Runtime == "native") permissions.Add(NativePermission);
            // The Scope lists each group once, in the order of the permissions.
            var groups = permissions.Select(x => x.Group).Distinct().ToArray();
            PermissionsSection(flow, new[] { new[] { "Scope", groups.Length == 0 ? "None" : string.Join(", ", groups) } }, permissions);
        }

        // The two-column table of the Info tab: a name and its value in each row. A long value wraps.
        // A row of warn that is true shows its value in the color of a warning.
        TableLayoutPanel InfoTable(FlowLayoutPanel flow, string[][] info, params int[] warn)
        {
            var tbl = new TableLayoutPanel { AutoSize = true, ColumnCount = 2, Tag = "panel", Margin = new Padding(0, 0, 0, 12) };
            tbl.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 100));
            tbl.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 230));
            foreach (var kv in info) {
                int row = tbl.RowCount++;
                var k = L(kv[0], false, true);
                k.Anchor = AnchorStyles.Left;
                tbl.Controls.Add(k, 0, row);
                var v = L(kv[1], false, false);
                v.Anchor = AnchorStyles.Left;
                v.MaximumSize = new Size(230, 0);
                if (Array.IndexOf(warn, row) >= 0) v.Tag = "warn";
                tbl.Controls.Add(v, 1, row);
                tbl.RowStyles.Add(new RowStyle(SizeType.Absolute, Math.Max(28, v.PreferredSize.Height + 10)));
            }
            flow.Controls.Add(tbl);
            return tbl;
        }

        // The last section of the Info tab, the same for a plugin and for a mod: the Scope (the areas that the item
        // changes) and the Permissions (what it may do), like the permissions of a role in Discord. A tooltip says more.
        void PermissionsSection(FlowLayoutPanel flow, string[][] scopeRows, List<Permission> permissions, params int[] warn)
        {
            var heading = L("Permissions and Scope", true, false);
            heading.Margin = new Padding(0, 4, 0, 6);
            flow.Controls.Add(heading);
            InfoTable(flow, scopeRows, warn);
            var label = L("Permissions", false, true);
            label.Margin = new Padding(0, 0, 0, 4);
            flow.Controls.Add(label);
            if (permissions.Count == 0) permissions = new List<Permission> { new Permission("none", "", "None", "") };
            foreach (var permission in permissions) {
                var line = L("•  " + permission.Name, false, false);
                line.MaximumSize = new Size(330, 0);
                line.Margin = new Padding(0, 0, 0, 3);
                if (permission.Tip.Length > 0) UI.Tips.SetToolTip(line, permission.Tip);
                if (permission.Group == "Administrator") line.Tag = "warn";
                flow.Controls.Add(line);
            }
        }

        // ------------------------------------------------------------ plugin settings

        // One setting of a plugin, as the server lists it. The server checks every value again, so this form only helps.
        sealed class PluginSetting
        {
            public string Key, Type, Value, Default, Min, Max, Label, Help;
            public bool Live, Admin, Pending, Reset;
            public Control Editor;
        }

        // The listing of the server: SETTING, id, key, type, value, default, min, max (or choices), live, admin, pending, label, help.
        static List<PluginSetting> ParsePluginSettings(string id, string output)
        {
            var result = new List<PluginSetting>();
            foreach (string line in output.Replace("\r", "").Split('\n')) {
                if (!line.StartsWith("SETTING\t", StringComparison.Ordinal)) continue;
                string[] f = line.Split('\t');
                if (f.Length != 13 || f[1] != id || !Regex.IsMatch(f[2], @"\A[a-z][a-z0-9_]{0,31}\z")) continue;
                if (Array.IndexOf(new[] { "flag", "int", "float", "text", "choice", "secret" }, f[3]) < 0) continue;
                result.Add(new PluginSetting {
                    Key = f[2], Type = f[3], Value = f[4], Default = f[5], Min = f[6], Max = f[7],
                    Live = f[8] == "1", Admin = f[9] == "1", Pending = f[10] == "1", Label = f[11], Help = f[12]
                });
            }
            return result;
        }

        static Control SettingEditor(PluginSetting s)
        {
            int number;
            decimal low, high;
            switch (s.Type) {
            case "flag":
                return new Switch { On = s.Value == "1" };
            case "int":
                if (int.TryParse(s.Min, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out number)) low = number; else low = int.MinValue;
                if (int.TryParse(s.Max, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out number)) high = number; else high = int.MaxValue;
                decimal start;
                if (!decimal.TryParse(s.Value, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out start)) start = low;
                var field = new NumberField(140) { Minimum = low, Maximum = high };
                field.Value = start;
                return field;
            case "choice":
                var box = new Dropdown(180);
                foreach (string name in s.Max.Split(',')) box.Items.Add(name);
                box.SelectedItem = s.Value;
                return box;
            case "secret":
                // A secret shows no value. The field stays empty until the administrator types a new one.
                var secret = new TextField(180, false);
                secret.Box.UseSystemPasswordChar = true;
                secret.Box.MaxLength = 63;
                return secret;
            default:
                int most;
                if (!int.TryParse(s.Max, out most) || most < 1 || most > 63) most = 63;
                var text = new TextField(180, false);
                text.Box.MaxLength = most;
                text.Text = s.Value;
                return text;
            }
        }

        static string SettingEditorValue(PluginSetting s)
        {
            if (s.Type == "flag") return ((Switch)s.Editor).On ? "1" : "0";
            if (s.Type == "int") return ((NumberField)s.Editor).Value.ToString(CultureInfo.InvariantCulture);
            if (s.Type == "choice") return ((Dropdown)s.Editor).SelectedItem as string ?? s.Value;
            return ((TextField)s.Editor).Text.Trim();
        }

        static void SetEditorDefault(PluginSetting s)
        {
            if (s.Type == "flag") ((Switch)s.Editor).On = s.Default == "1";
            else if (s.Type == "secret") ((TextField)s.Editor).Text = "";
            else if (s.Type == "choice") ((Dropdown)s.Editor).SelectedItem = s.Default;
            else if (s.Type == "int") {
                decimal d;
                if (decimal.TryParse(s.Default, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out d)) ((NumberField)s.Editor).Value = d;
            } else ((TextField)s.Editor).Text = s.Default;
        }

        // The settings of the selected plugin. The listing comes from the server tool (no DLL runs), so the tab fills a moment after it opens.
        void SettingsTab(FlowLayoutPanel flow, PluginMetadata p)
        {
            var wait = L("Reading the settings…", false, true);
            flow.Controls.Add(wait);
            LoadPluginSettings(flow, wait, p.Id);
        }

        async void LoadPluginSettings(FlowLayoutPanel flow, Label wait, string id)
        {
            id = PluginActionId(id);
            if (id == null) { wait.Text = "This plugin has an invalid identifier."; return; }
            if (pluginBusy || updating) { wait.Text = "Try again in a moment."; return; }
            pluginBusy = true;
            SetState(serverState);
            string selectedFolder = folder;
            List<PluginSetting> rows;
            try {
                string output = await Task.Run(() => RunPluginTool(selectedFolder, "--plugin-config " + id));
                rows = ParsePluginSettings(id, output);
            } catch (Exception ex) {
                wait.Text = "Cannot read the settings: " + ex.Message;
                return;
            } finally { pluginBusy = false; SetState(serverState); }
            // The user may have chosen another plugin or tab while the tool ran.
            if (flow.IsDisposed || !pluginDetail.Controls.Contains(flow) || selectedPluginId != id || pluginTab != 2) return;
            if (rows.Count == 0) { wait.Text = "This plugin has no settings."; return; }
            flow.Controls.Remove(wait);
            var tbl = new TableLayoutPanel { AutoSize = true, ColumnCount = 3, Tag = "panel", Margin = new Padding(0, 0, 0, 12) };
            tbl.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 130));
            tbl.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 150));
            tbl.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 60));
            var save = new FlatButton("Save") { Kind = "primary", Enabled = false, Margin = new Padding(0, 0, 8, 0) };
            var revert = new FlatButton("Revert") { Enabled = false, Margin = new Padding(0) };
            EventHandler changed = delegate { save.Enabled = true; revert.Enabled = true; save.Invalidate(); revert.Invalidate(); };
            foreach (PluginSetting s in rows) {
                int row = tbl.RowCount++;
                tbl.RowStyles.Add(new RowStyle(SizeType.Absolute, 44));
                var lab = L(s.Label + (s.Live ? "" : " (restart needed)") + (s.Pending ? " *" : ""), false, false);
                lab.MaximumSize = new Size(124, 0);
                lab.Anchor = AnchorStyles.Left;
                tbl.Controls.Add(lab, 0, row);
                s.Editor = SettingEditor(s);
                s.Editor.Anchor = AnchorStyles.Left;
                if (s.Help.Length > 0) { UI.Tips.SetToolTip(lab, s.Help); UI.Tips.SetToolTip(s.Editor, s.Help); }
                tbl.Controls.Add(s.Editor, 1, row);
                PluginSetting current = s;
                var reset = new FlatButton("Default") { Width = 56, Margin = new Padding(0), Anchor = AnchorStyles.Left };
                reset.Click += delegate { current.Reset = true; SetEditorDefault(current); changed(null, EventArgs.Empty); };
                tbl.Controls.Add(reset, 2, row);
                if (s.Editor is Switch) ((Switch)s.Editor).Changed += changed;
                else if (s.Editor is Dropdown) ((Dropdown)s.Editor).SelectedIndexChanged += changed;
                else ((TextField)s.Editor).TextChanged += changed;
            }
            flow.Controls.Add(tbl);
            var done = L("", false, false);
            done.Margin = new Padding(12, 8, 0, 0);
            save.Click += async delegate
            {
                save.Enabled = false; revert.Enabled = false;
                var changes = new List<PluginSetting>();
                foreach (PluginSetting s in rows) {
                    string now = SettingEditorValue(s);
                    // A secret changes only when the administrator typed something, or asked for the default.
                    if (s.Reset || (s.Type == "secret" ? now.Length > 0 : now != s.Value)) { s.Value = now; changes.Add(s); }
                }
                await SavePluginSettings(id, selectedFolder, changes);
                done.Text = "Saved ✓";
                done.Tag = "ok";
                done.ForeColor = UI.T.Ok;
            };
            revert.Click += delegate { RenderPluginDetail(); };
            var bar = new FlowLayoutPanel { AutoSize = true, WrapContents = false, Tag = "panel", Margin = new Padding(0) };
            bar.Controls.Add(save);
            bar.Controls.Add(revert);
            bar.Controls.Add(done);
            flow.Controls.Add(bar);
            Skin.Apply(flow);
        }

        // Saves each changed value with the file command when the server is stopped, and with a local command when the server runs.
        async Task SavePluginSettings(string id, string selectedFolder, List<PluginSetting> changes)
        {
            id = PluginActionId(id);
            if (id == null) { message.Text = "This plugin has an invalid identifier."; return; }
            if (changes.Count == 0) { message.Text = "No changes."; return; }
            int saved = 0;
            var failures = new List<string>();
            foreach (PluginSetting s in changes) {
                // No value means the default. Text cannot be empty, so an empty text asks for the default too.
                bool useDefault = s.Reset || s.Value.Length == 0;
                if (!Regex.IsMatch(s.Value, @"\A[\x20-\x7e]*\z") || s.Value.IndexOf('"') >= 0 || s.Value.IndexOf(';') >= 0) {
                    failures.Add(s.Key);
                    continue;
                }
                if (server != null) {
                    SendPluginCommand("plugins config " + id + " " + s.Key + (useDefault ? "" : " " + s.Value));
                    saved++;
                    continue;
                }
                try {
                    string arguments = "--plugin-config " + id + " " + s.Key + (useDefault ? "" : " " + QuoteProcessArgument(s.Value));
                    await Task.Run(() => RunPluginTool(selectedFolder, arguments));
                    saved++;
                } catch (Exception ex) { failures.Add(s.Key + ": " + ex.Message); }
            }
            message.Text = saved + " setting(s) sent." + (server != null ? " Check the console for the result." : " Changes apply at the next server start.") +
                (failures.Count > 0 ? " Refused: " + string.Join(", ", failures.ToArray()) : "");
        }
    }
}
