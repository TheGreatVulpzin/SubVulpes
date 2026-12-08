// The folders and the order of the Plugins page. They only sort the list: they never change a state, an approval or plugins.ini.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading.Tasks;
using System.Windows.Forms;
using SubVulpes.Ui;

namespace SubVulpes
{
    partial class LauncherForm
    {
        // The folders, the folder of each plugin and the order that the user chose. The launcher keeps them in
        // plugin-folders.ini next to launcher.ini. The server never reads that file, so it cannot change what the server loads.
        internal sealed class PluginFolders
        {
            internal const int MaxFolders = 64, MaxName = 40;
            const string Heading = "# Folders and order of the Plugins page. Only the launcher reads this file.";
            // The folders in the order of the list.
            readonly List<string> names = new List<string>();
            readonly Dictionary<string, string> folderOf = new Dictionary<string, string>(StringComparer.Ordinal);
            readonly HashSet<string> closed = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            // The plugin ids in the order of the user. A plugin that is not here comes after the others.
            readonly List<string> order = new List<string>();

            internal List<string> Names { get { return new List<string>(names); } }

            // The stored spelling of a folder name, or null when no folder has this name.
            internal string Find(string name)
            {
                return name == null ? null : names.FirstOrDefault(n => string.Equals(n, name, StringComparison.OrdinalIgnoreCase));
            }

            // An item is a plugin (its id) or a mod ("mod:" and the name of its folder in overrosa/mods).
            internal static bool ItemKeyValid(string key)
            {
                if (key == null) return false;
                return key.StartsWith(ModKeyPrefix, StringComparison.Ordinal) ? SafeModFolder(key.Substring(ModKeyPrefix.Length)) : PluginId(key);
            }

            // The folder of a plugin, or null when the plugin is in no folder.
            internal string FolderOf(string id)
            {
                string name;
                return id != null && folderOf.TryGetValue(id, out name) ? name : null;
            }

            // The place of a plugin in the order of the user, or -1 when it has none.
            internal int Rank(string id) { return order.IndexOf(id); }

            internal bool IsOpen(string name) { return !closed.Contains(name); }

            internal void SetOpen(string name, bool open)
            {
                string found = Find(name);
                if (found == null) return;
                if (open) closed.Remove(found);
                else closed.Add(found);
            }

            // A name without spaces at the ends, or null when it is empty, too long or has control characters.
            internal static string CleanName(string name)
            {
                if (name == null) return null;
                name = name.Trim();
                if (name.Length == 0 || name.Length > MaxName || name.Any(char.IsControl)) return null;
                return name;
            }

            // Why a name cannot be used, or null when it can. The folder named in `except` may keep its own name.
            internal string Problem(string name, string except)
            {
                if (name == null || name.Trim().Length == 0) return "Type a name for the folder.";
                string clean = CleanName(name);
                if (clean == null) return "A folder name has at most " + MaxName + " characters and no control characters.";
                string same = Find(clean);
                if (same != null && !string.Equals(same, except, StringComparison.OrdinalIgnoreCase)) return "A folder named " + same + " exists already.";
                if (except == null && names.Count >= MaxFolders) return "The launcher keeps at most " + MaxFolders + " folders.";
                return null;
            }

            // A new folder goes to the end of the folders.
            internal void Add(string name)
            {
                string clean = CleanName(name);
                if (clean == null || Find(clean) != null || names.Count >= MaxFolders) throw new ArgumentException("The folder name cannot be used.");
                names.Add(clean);
            }

            internal void Rename(string old, string name)
            {
                string from = Find(old), clean = CleanName(name);
                if (from == null || clean == null) throw new ArgumentException("The folder name cannot be used.");
                string other = Find(clean);
                if (other != null && other != from) throw new ArgumentException("A folder with this name exists already.");
                names[names.IndexOf(from)] = clean;
                foreach (string id in folderOf.Where(pair => pair.Value == from).Select(pair => pair.Key).ToList()) folderOf[id] = clean;
                if (closed.Remove(from)) closed.Add(clean);
            }

            // Deletes a folder. Its plugins stay installed and go back to the list without a folder.
            internal void Delete(string name)
            {
                string found = Find(name);
                if (found == null) return;
                names.Remove(found);
                closed.Remove(found);
                foreach (string id in folderOf.Where(pair => pair.Value == found).Select(pair => pair.Key).ToList()) folderOf.Remove(id);
            }

            // Puts a plugin in a folder, or in no folder when the name is null. A plugin is in one folder at most.
            internal void Assign(string id, string name)
            {
                if (!ItemKeyValid(id)) return;
                string found = Find(name);
                if (found == null) folderOf.Remove(id);
                else folderOf[id] = found;
                if (!order.Contains(id)) order.Add(id);
            }

            // The order of the user becomes the given order. Plugins that it does not name keep their places after it.
            internal void SetOrder(IEnumerable<string> ids)
            {
                var fresh = ids.Where(ItemKeyValid).Distinct().ToList();
                fresh.AddRange(order.Where(id => !fresh.Contains(id)));
                order.Clear();
                order.AddRange(fresh);
            }

            // Puts a plugin in a folder (null for none) next to another plugin: before it, or after it when `after` is set.
            // Without that other plugin the plugin goes to the end.
            internal void Place(string id, string name, string anchor, bool after)
            {
                if (!ItemKeyValid(id) || id == anchor) return;
                Assign(id, name);
                order.Remove(id);
                int at = anchor == null ? -1 : order.IndexOf(anchor);
                if (at < 0) order.Add(id);
                else order.Insert(after ? at + 1 : at, id);
            }

            // Moves a folder next to another folder, or to the end without one.
            internal void MoveFolder(string name, string anchor, bool after)
            {
                string found = Find(name), other = Find(anchor);
                if (found == null || found == other) return;
                names.Remove(found);
                int at = other == null ? -1 : names.IndexOf(other);
                if (at < 0) names.Add(found);
                else names.Insert(after ? at + 1 : at, found);
            }

            // Reads the file. A line that is not valid is skipped, so a damaged line never loses the other folders.
            internal static PluginFolders Parse(string text)
            {
                var result = new PluginFolders();
                var plugins = new List<string>();
                var shut = new List<string>();
                foreach (string raw in (text ?? "").Replace("\r\n", "\n").Split('\n')) {
                    int equal = raw.IndexOf('=');
                    if (raw.StartsWith("#", StringComparison.Ordinal) || equal < 0) continue;
                    string key = raw.Substring(0, equal), value = raw.Substring(equal + 1);
                    if (key == "folder") {
                        string clean = CleanName(value);
                        if (clean != null && result.Find(clean) == null && result.names.Count < MaxFolders) result.names.Add(clean);
                    } else if (key == "plugin") plugins.Add(value);
                    else if (key == "mod") plugins.Add(ModKeyPrefix + value);
                    else if (key == "closed") shut.Add(value);
                }
                // The plugin lines give the order. A folder counts only when the file names it.
                foreach (string value in plugins) {
                    int comma = value.IndexOf(',');
                    if (comma < 0) result.Assign(value, null);
                    else if (comma > 0) result.Assign(value.Substring(0, comma), CleanName(value.Substring(comma + 1)));
                }
                foreach (string value in shut) result.SetOpen(CleanName(value), false);
                return result;
            }

            internal string Format()
            {
                var lines = new List<string> { Heading };
                foreach (string name in names) lines.Add("folder=" + name);
                foreach (string name in names.Where(n => closed.Contains(n))) lines.Add("closed=" + name);
                foreach (string id in order) {
                    string name = FolderOf(id);
                    bool mod = id.StartsWith(ModKeyPrefix, StringComparison.Ordinal);
                    lines.Add((mod ? "mod=" + id.Substring(ModKeyPrefix.Length) : "plugin=" + id) + (name != null ? "," + name : ""));
                }
                return string.Join("\r\n", lines.ToArray()) + "\r\n";
            }

            // A missing file gives no folders. A file that cannot be read throws, so that the caller does not write over it.
            internal static PluginFolders Load(string path)
            {
                if (!System.IO.File.Exists(path)) return new PluginFolders();
                if (new FileInfo(path).Length > 1024 * 1024) throw new IOException("The file is larger than 1 MB.");
                return Parse(System.IO.File.ReadAllText(path, Encoding.UTF8));
            }

            // Writes a new file first and then puts it in place, so that a failed write keeps the old folders.
            internal void Save(string path)
            {
                string temporary = path + ".tmp";
                System.IO.File.WriteAllText(temporary, Format(), new UTF8Encoding(false));
                if (System.IO.File.Exists(path)) System.IO.File.Replace(temporary, path, null);
                else System.IO.File.Move(temporary, path);
            }
        }

        // The tag of a folder row in the plugin table.
        sealed class FolderRow
        {
            public string Name;
            public int Count;
            public bool Open;
            // Every item of the folder is on. An empty folder is off.
            public bool On;
        }

        // Where a dragged row lands. A line shows a place between rows, a frame shows a folder that takes the plugin.
        sealed class DropPlace
        {
            public string Folder, Anchor;
            public bool After, Into;
            public int LineY = -1, FrameRow = -1;
        }

        PluginFolders folders = new PluginFolders();
        // A file that could not be read is never written over. The folders of this session are then not saved.
        string foldersProblem;
        // The folder row that keeps the focus after the table is drawn again.
        string focusFolder;
        // The items (plugins and mods) of the table in the order that it shows them, folders or not, so that a drag can keep that order.
        List<object> tableOrder = new List<object>();
        // The keys of the items that stand under an open folder row. They get the tint and the line of their folder.
        readonly HashSet<string> folderMembers = new HashSet<string>();
        object dragItem;
        int dragRow = -1;
        Point dragStart;
        DropPlace drop;

        string FoldersPath { get { return Path.Combine(launcherFolder, "plugin-folders.ini"); } }

        void LoadFolders()
        {
            try { folders = PluginFolders.Load(FoldersPath); foldersProblem = null; }
            catch (Exception ex) {
                folders = new PluginFolders();
                foldersProblem = "Cannot read plugin-folders.ini: " + ex.Message;
                // The status bar may not exist yet when the page loads. SaveFolders shows the problem later.
                if (message != null) message.Text = foldersProblem;
            }
        }

        void SaveFolders()
        {
            if (foldersProblem != null) { message.Text = foldersProblem + " The folders are not saved."; return; }
            try { folders.Save(FoldersPath); }
            catch (Exception ex) { message.Text = "Cannot save the plugin folders: " + ex.Message; }
        }

        // The key of an item of the table in the folders: the id of a plugin, "mod:" and the folder of a mod, or null.
        static string KeyOf(object item)
        {
            var p = item as PluginMetadata;
            if (p != null) return p.Id;
            var m = item as OverRosaMod;
            return m == null ? null : ModKey(m);
        }

        string ItemName(object item)
        {
            var p = item as PluginMetadata;
            if (p != null) return p.DisplayName;
            var m = item as OverRosaMod;
            return m == null ? "" : m.Name;
        }

        // Every item that the table can list: the plugins and, with OverRosa compatibility on, the mods.
        // The kind filter of the table chooses which kinds stay.
        List<object> AllItems()
        {
            var items = new List<object>();
            if (kindFilter != 2) items.AddRange(plugins);
            if (overRosaMode && kindFilter != 1) items.AddRange(overRosaMods);
            return items;
        }

        // The item of a key, or null.
        object ItemOf(string key)
        {
            if (key == null) return null;
            if (key.StartsWith(ModKeyPrefix, StringComparison.Ordinal))
                return overRosaMods.FirstOrDefault(m => string.Equals(ModKey(m), key, StringComparison.OrdinalIgnoreCase));
            return FindPlugin(key);
        }

        // Without a sorted column the table follows the order of the user. An item without a place keeps the order of the list:
        // the plugins of the server first, then the mods.
        List<object> CustomOrder(List<object> list)
        {
            Func<object, int> rank = o => { string k = KeyOf(o); int r = k == null ? -1 : folders.Rank(k); return r < 0 ? int.MaxValue : r; };
            return list.Select((p, i) => new { p, i }).OrderBy(x => rank(x.p)).ThenBy(x => x.i).Select(x => x.p).ToList();
        }

        // The rows of the table: each folder with its items under it, then the items without a folder.
        // A search shows only the folders that hold a match and opens them. A folder whose name matches shows all its items.
        void AddItemRows(List<object> sorted, List<object> shown, string term)
        {
            bool searching = term.Length > 0;
            folderMembers.Clear();
            tableOrder = new List<object>();
            foreach (string name in folders.Names) {
                bool named = searching && name.IndexOf(term, StringComparison.CurrentCultureIgnoreCase) >= 0;
                var members = (named ? sorted : shown).Where(p => folders.FolderOf(KeyOf(p)) == name).ToList();
                tableOrder.AddRange(sorted.Where(p => folders.FolderOf(KeyOf(p)) == name));
                if (searching && members.Count == 0 && !named) continue;
                bool open = searching || folders.IsOpen(name);
                int f = pluginGrid.Rows.Add(name, "", "", "", "", "", "", "");
                pluginGrid.Rows[f].Tag = new FolderRow { Name = name, Count = members.Count, Open = open, On = FolderOn(name) };
                if (name == focusFolder) pluginGrid.CurrentCell = pluginGrid.Rows[f].Cells[0];
                if (!open) continue;
                foreach (var p in members) { folderMembers.Add(KeyOf(p)); AddItemRow(p, true); }
            }
            tableOrder.AddRange(sorted.Where(p => folders.FolderOf(KeyOf(p)) == null));
            foreach (var p in shown) if (folders.FolderOf(KeyOf(p)) == null) AddItemRow(p, false);
            focusFolder = null;
        }

        void AddItemRow(object item, bool inFolder)
        {
            int r;
            var p = item as PluginMetadata;
            var m = item as OverRosaMod;
            if (p != null) r = pluginGrid.Rows.Add(p.DisplayName, p.Version, StateLabel(p), RiskOf(p), SourceOfPlugin(p), AuthorOf(p), "", "");
            else {
                string risk = ModRisk(m);
                r = pluginGrid.Rows.Add(m.Name, m.Version, ModStateLabel(m), risk == null ? "" : risk,
                    ModSource(m), m.Author, "", ModSkippable(m) ? "Yes" : "No");
            }
            pluginGrid.Rows[r].Tag = item;
            // An item in a folder stands under the name of its folder, after the folder icon.
            if (inFolder) pluginGrid.Rows[r].Cells[0].Style.Padding = new Padding(28, 0, 0, 0);
            if (p != null && p.Id == selectedPluginId && focusFolder == null) pluginGrid.CurrentCell = pluginGrid.Rows[r].Cells[0];
        }

        // The items of a folder, whatever the filter and the search show.
        List<object> FolderMembers(string name)
        {
            return FolderItems().Where(o => folders.FolderOf(KeyOf(o)) == name).ToList();
        }

        bool ItemOn(object item)
        {
            var p = item as PluginMetadata;
            return p != null ? p.State != "disabled" : ModWillBeOn((OverRosaMod)item);
        }

        // The switch of a folder is on when every item in it is on.
        bool FolderOn(string name)
        {
            var members = FolderMembers(name);
            return members.Count > 0 && members.All(o => ItemOn(o));
        }

        // The left of the switches. With folders, a gutter holds the arrow and the line of a folder and the switches stand
        // in one column at its right. Without a folder the switches stand near the edge.
        int SwitchGutter { get { return folders.Names.Count > 0 ? GuideX + 12 : 8; } }

        // Turns every item of a folder on, or off when every item is on already. A plugin that is required stays on.
        // The changes go one after the other: the plugin tool runs one request at a time.
        async Task ToggleFolder(string name)
        {
            var members = FolderMembers(name);
            if (members.Count == 0) { message.Text = "The folder " + name + " is empty."; return; }
            bool target = !members.All(o => ItemOn(o));
            int changed = 0;
            foreach (object item in members) {
                if (ItemOn(item) == target) continue;
                var p = item as PluginMetadata;
                if (p != null) {
                    if (p.Required == "1" && !target) continue;
                    await ChangePlugin(p.Id, target);
                } else RequestModChange((OverRosaMod)item, target ? "on" : "off");
                changed++;
            }
            message.Text = changed == 0 ? "Nothing changed in the folder " + name + "." :
                changed + (changed == 1 ? " item is " : " items are ") + (target ? "on" : "off") + " in the folder " + name + ".";
        }

        FolderRow CurrentFolderRow()
        {
            return pluginGrid.CurrentRow == null ? null : pluginGrid.CurrentRow.Tag as FolderRow;
        }

        void SetFolderOpen(string name, bool open)
        {
            folders.SetOpen(name, open);
            SaveFolders();
            focusFolder = name;
            RebuildPlugins();
        }

        // The keys of a folder row: Space opens or closes it, Left closes it and Right opens it.
        bool FolderKey(FolderRow row, Keys key)
        {
            if (key == Keys.Space) SetFolderOpen(row.Name, !row.Open);
            else if (key == Keys.Left && row.Open) SetFolderOpen(row.Name, false);
            else if (key == Keys.Right && !row.Open) SetFolderOpen(row.Name, true);
            else return false;
            return true;
        }

        // The colors of a folder: a band for its row and a light tint for the plugins in it, so that they read as one group.
        static Color FolderBand(bool selected) { return Icons.Blend(UI.T.Panel, UI.T.Accent, selected ? 0.22 : 0.12); }
        static Color FolderTint(bool selected) { return selected ? UI.T.Chip : Icons.Blend(UI.T.Panel, UI.T.Accent, 0.05); }

        // The x of the line that joins a folder to its plugins, under the middle of the arrow of the folder.
        const int GuideX = 18;

        void PaintFolderCell(DataGridViewCellPaintingEventArgs e, FolderRow row)
        {
            var g = e.Graphics;
            bool selected = (e.State & DataGridViewElementStates.Selected) != 0;
            using (var b = new SolidBrush(FolderBand(selected))) g.FillRectangle(b, e.CellBounds);
            e.Paint(e.ClipBounds, DataGridViewPaintParts.Border);
            int my = e.CellBounds.Y + e.CellBounds.Height / 2;
            if (e.ColumnIndex == 6) {
                Icons.Draw(g, row.Open ? "chevron-down" : "chevron-right", e.CellBounds.X + GuideX - 8, my - 8, UI.T.AccentFg);
                // The switch of the folder stands in the column of the switches of its items.
                g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
                Switch.Draw(g, new Rectangle(e.CellBounds.X + SwitchGutter, e.CellBounds.Y + (e.CellBounds.Height - 20) / 2, 36, 20), row.On);
                // The line starts under the arrow of an open folder that has plugins.
                if (row.Open && row.Count > 0)
                    using (var pen = new Pen(Icons.Blend(UI.T.Panel, UI.T.Accent, 0.6), 2f))
                        g.DrawLine(pen, e.CellBounds.X + GuideX, my + 9, e.CellBounds.X + GuideX, e.CellBounds.Bottom);
            } else if (e.ColumnIndex == 0) {
                Icons.Draw(g, "folder", e.CellBounds.X + 4, my - 8, UI.T.AccentFg);
                var bold = UI.F(9.5f, FontStyle.Bold);
                var small = UI.F(9f, FontStyle.Regular);
                string noun = overRosaMode ? "item" : "plugin";
                string count = row.Count == 0 ? "empty" : row.Count == 1 ? "1 " + noun : row.Count + " " + noun + "s";
                int countWidth = TextRenderer.MeasureText(g, count, small, new Size(999, 30), TextFormatFlags.NoPadding).Width;
                int left = e.CellBounds.X + 30, room = Math.Max(0, e.CellBounds.Right - left - countWidth - 14);
                int nameWidth = Math.Min(room, TextRenderer.MeasureText(g, row.Name, bold, new Size(999, 30), TextFormatFlags.NoPadding).Width + 2);
                TextRenderer.DrawText(g, row.Name, bold, new Rectangle(left, e.CellBounds.Y, nameWidth, e.CellBounds.Height),
                    UI.T.Fg, TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding | TextFormatFlags.EndEllipsis);
                TextRenderer.DrawText(g, count, small, new Rectangle(left + nameWidth + 10, e.CellBounds.Y, countWidth + 4, e.CellBounds.Height),
                    UI.T.Muted, TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding);
            }
            e.Handled = true;
        }

        // An item under an open folder: the tint of the folder, and in the switch column the line of the folder.
        // It returns the left of the switch, which moves to the right of the line.
        int PaintMemberCell(DataGridViewCellPaintingEventArgs e, string key)
        {
            if (key == null || !folderMembers.Contains(key)) return SwitchGutter;
            bool selected = (e.State & DataGridViewElementStates.Selected) != 0;
            e.CellStyle.BackColor = FolderTint(false);
            e.CellStyle.SelectionBackColor = FolderTint(true);
            if (e.ColumnIndex != 6) return SwitchGutter;
            using (var b = new SolidBrush(FolderTint(selected))) e.Graphics.FillRectangle(b, e.CellBounds);
            e.Paint(e.ClipBounds, DataGridViewPaintParts.Border);
            string below = e.RowIndex + 1 >= pluginGrid.Rows.Count ? null : KeyOf(pluginGrid.Rows[e.RowIndex + 1].Tag);
            bool last = below == null || !folderMembers.Contains(below);
            int x = e.CellBounds.X + GuideX, my = e.CellBounds.Y + e.CellBounds.Height / 2;
            using (var pen = new Pen(Icons.Blend(UI.T.Panel, UI.T.Accent, 0.6), 2f)) {
                DrawGuide(e.Graphics, pen, x, e.CellBounds.Y, last ? my : e.CellBounds.Bottom, my);
            }
            return SwitchGutter;
        }

        static void DrawGuide(Graphics g, Pen pen, int x, int top, int bottom, int middle)
        {
            g.DrawLine(pen, x, top, x, bottom);
            g.DrawLine(pen, x, middle, x + 7, middle);
        }

        static ToolStripMenuItem MenuItem(string text)
        {
            return new ToolStripMenuItem(text) { ForeColor = UI.T.Fg, Padding = new Padding(2, 4, 2, 4) };
        }

        // ------------------------------------------------------------ drag and drop

        // A row starts to move when the mouse goes a few pixels with the left button down.
        void TableMouseDown(object s, MouseEventArgs e)
        {
            var hit = pluginGrid.HitTest(e.X, e.Y);
            dragRow = e.Button == MouseButtons.Left && hit.Type == DataGridViewHitTestType.Cell ? hit.RowIndex : -1;
            dragStart = e.Location;
        }

        void TableMouseMove(object s, MouseEventArgs e)
        {
            if (dragRow < 0 || dragRow >= pluginGrid.Rows.Count || (e.Button & MouseButtons.Left) == 0) return;
            Size limit = SystemInformation.DragSize;
            if (Math.Abs(e.X - dragStart.X) <= limit.Width && Math.Abs(e.Y - dragStart.Y) <= limit.Height) return;
            dragItem = pluginGrid.Rows[dragRow].Tag;
            dragRow = -1;
            // Only a row with a key moves: a plugin, a mod or a folder. A mod folder that the launcher does not touch stays where it is.
            if (!(dragItem is FolderRow) && KeyOf(dragItem) == null) { dragItem = null; return; }
            // The table takes a drop only during its own drag. A package file dropped on it still goes to the window.
            pluginGrid.AllowDrop = true;
            try { pluginGrid.DoDragDrop("subvulpes-plugin-row", DragDropEffects.Move); }
            finally {
                pluginGrid.AllowDrop = false;
                dragItem = null;
                SetDrop(null);
            }
        }

        void TableDragOver(object s, DragEventArgs e)
        {
            if (dragItem == null) { e.Effect = DragDropEffects.None; return; }
            Point at = pluginGrid.PointToClient(new Point(e.X, e.Y));
            ScrollWhileDragging(at.Y);
            DropPlace place = FindDrop(at);
            e.Effect = place == null ? DragDropEffects.None : DragDropEffects.Move;
            SetDrop(place);
        }

        void TableDragDrop(object s, DragEventArgs e)
        {
            DropPlace place = drop;
            object item = dragItem;
            SetDrop(null);
            if (place == null || item == null) return;
            // The order on the screen becomes the order of the user, also when a column sorted it.
            folders.SetOrder(tableOrder.Select(o => KeyOf(o)));
            sortColumn = -1;
            string key = KeyOf(item);
            var folderRow = item as FolderRow;
            if (key != null) {
                folders.Place(key, place.Folder, place.Anchor, place.After);
                string label = ItemName(item);
                message.Text = place.Folder == null ? label + " is in no folder." : label + " is in the folder " + place.Folder + ".";
            } else if (folderRow != null) {
                folders.MoveFolder(folderRow.Name, place.Folder, place.After);
                focusFolder = folderRow.Name;
            }
            SaveFolders();
            RebuildPlugins();
        }

        void ScrollWhileDragging(int y)
        {
            if (pluginGrid.Rows.Count == 0) return;
            int first = pluginGrid.FirstDisplayedScrollingRowIndex;
            if (first < 0) return;
            if (y < pluginGrid.ColumnHeadersHeight + 12 && first > 0) pluginGrid.FirstDisplayedScrollingRowIndex = first - 1;
            else if (y > pluginGrid.ClientSize.Height - 16 && first < pluginGrid.Rows.Count - 1) pluginGrid.FirstDisplayedScrollingRowIndex = first + 1;
        }

        // The folder of a row of the table: the folder row itself, or the folder of a plugin under an open folder.
        string RowFolder(int row)
        {
            object tag = pluginGrid.Rows[row].Tag;
            var f = tag as FolderRow;
            if (f != null) return f.Name;
            string key = KeyOf(tag);
            return key != null && folderMembers.Contains(key) ? folders.FolderOf(key) : null;
        }

        // The last row of the group of a folder: its last plugin, or the folder row when it shows none.
        int GroupEnd(int row)
        {
            string name = RowFolder(row);
            while (row + 1 < pluginGrid.Rows.Count && !(pluginGrid.Rows[row + 1].Tag is FolderRow) && RowFolder(row + 1) == name && name != null) row++;
            return row;
        }

        int RowTop(int row) { return pluginGrid.GetRowDisplayRectangle(row, false).Top; }
        int RowBottom(int row) { return pluginGrid.GetRowDisplayRectangle(row, false).Bottom; }

        DropPlace FindDrop(Point at)
        {
            var hit = pluginGrid.HitTest(at.X, at.Y);
            int row = hit.Type == DataGridViewHitTestType.Cell ? hit.RowIndex : -1;
            int lastRow = pluginGrid.Rows.Count - 1;
            string dragKey = KeyOf(dragItem);
            if (dragKey != null) {
                if (row < 0) {
                    // Below the rows: the end of the plugins without a folder.
                    if (at.Y < pluginGrid.ColumnHeadersHeight) return null;
                    return new DropPlace { LineY = lastRow >= 0 ? RowBottom(lastRow) - 1 : pluginGrid.ColumnHeadersHeight };
                }
                var over = pluginGrid.Rows[row].Tag;
                var f = over as FolderRow;
                if (f != null) return new DropPlace { Folder = f.Name, Into = true, FrameRow = row };
                string targetKey = KeyOf(over);
                if (targetKey == null || targetKey == dragKey) return null;
                Rectangle box = pluginGrid.GetRowDisplayRectangle(row, false);
                bool after = at.Y >= box.Top + box.Height / 2;
                return new DropPlace { Folder = RowFolder(row), Anchor = targetKey, After = after, LineY = after ? box.Bottom - 1 : box.Top };
            }
            var moving = dragItem as FolderRow;
            if (moving == null) return null;
            string name = row >= 0 ? RowFolder(row) : null;
            if (name == null) {
                // Over a plugin without a folder or below the rows: the folder goes after the last folder.
                int end = -1;
                for (int i = 0; i <= lastRow; i++) if (RowFolder(i) != null) end = i;
                return new DropPlace { LineY = end >= 0 ? RowBottom(end) - 1 : pluginGrid.ColumnHeadersHeight };
            }
            if (name == moving.Name) return null;
            var head = pluginGrid.Rows[row].Tag as FolderRow;
            Rectangle rect = pluginGrid.GetRowDisplayRectangle(row, false);
            bool before = head != null && at.Y < rect.Top + rect.Height / 2;
            return new DropPlace { Folder = name, After = !before, LineY = before ? RowTop(row) : RowBottom(GroupEnd(row)) - 1 };
        }

        void SetDrop(DropPlace place)
        {
            bool same = place == null ? drop == null : drop != null && drop.LineY == place.LineY && drop.FrameRow == place.FrameRow;
            drop = place;
            if (!same) pluginGrid.Invalidate();
        }

        // The mark of the drop: a line between rows, or a frame around the folder that takes the plugin.
        void PaintDrop(object s, PaintEventArgs e)
        {
            if (drop == null) return;
            using (var pen = new Pen(UI.T.Accent, 2f)) {
                if (drop.FrameRow >= 0 && drop.FrameRow < pluginGrid.Rows.Count) {
                    Rectangle box = pluginGrid.GetRowDisplayRectangle(drop.FrameRow, false);
                    if (box.Height > 0) e.Graphics.DrawRectangle(pen, box.X + 1, box.Y + 1, box.Width - 3, box.Height - 3);
                } else if (drop.LineY >= 0) {
                    e.Graphics.DrawLine(pen, 0, drop.LineY, pluginGrid.ClientSize.Width, drop.LineY);
                }
            }
        }

        // ------------------------------------------------------------ menus and windows

        // Right click on a folder row.
        void FolderMenu(FolderRow row)
        {
            var menu = Dropdown.Menu();
            string name = row.Name;
            var choose = MenuItem(overRosaMode ? "Choose Plugins and Mods…" : "Choose Plugins…");
            var rename = MenuItem("Rename…");
            var open = MenuItem(row.Open ? "Collapse" : "Expand");
            var delete = MenuItem("Delete Folder…");
            delete.ForeColor = UI.T.Bad;
            choose.Click += delegate { ChooseFolderPlugins(name); };
            rename.Click += delegate { RenameFolder(name); };
            open.Click += delegate { SetFolderOpen(name, !row.Open); };
            delete.Click += delegate { DeleteFolder(name); };
            menu.Items.Add(choose);
            menu.Items.Add(rename);
            menu.Items.Add(open);
            menu.Items.Add(new ToolStripSeparator());
            menu.Items.Add(delete);
            menu.Show(Cursor.Position);
        }

        // The Move to Folder submenu of a plugin row or a mod row: each folder, a new folder, and no folder.
        // The key is the one of the item. An item without a key (a mod folder that the launcher does not touch) has a disabled menu.
        ToolStripMenuItem MoveMenu(string key, ContextMenuStrip owner)
        {
            var move = MenuItem("Move to Folder");
            var sub = (ToolStripDropDownMenu)move.DropDown;
            sub.ShowImageMargin = false;
            sub.ShowCheckMargin = true;
            sub.BackColor = UI.T.Panel;
            sub.Renderer = owner.Renderer;
            sub.Font = owner.Font;
            string id = key, current = folders.FolderOf(key);
            move.Enabled = key != null;
            foreach (string name in folders.Names) {
                var item = MenuItem(name);
                item.Checked = name == current;
                string target = name;
                item.Click += delegate { MoveItem(id, target); };
                sub.Items.Add(item);
            }
            if (sub.Items.Count > 0) sub.Items.Add(new ToolStripSeparator());
            var fresh = MenuItem("New Folder…");
            fresh.Click += delegate { NewFolder(id); };
            var none = MenuItem("No Folder");
            none.Checked = current == null;
            none.Enabled = current != null;
            none.Click += delegate { MoveItem(id, null); };
            sub.Items.Add(fresh);
            sub.Items.Add(none);
            return move;
        }

        void MoveItem(string key, string name)
        {
            object item = ItemOf(key);
            if (item == null) return;
            folders.Assign(key, name);
            SaveFolders();
            RebuildPlugins();
            string label = ItemName(item);
            message.Text = name == null ? label + " is in no folder." : label + " is in the folder " + name + ".";
        }

        // The items that a folder can hold: the plugins and, with OverRosa compatibility on, the mods that the launcher can move.
        // The filter of the table does not matter here.
        List<object> FolderItems()
        {
            var items = new List<object>(plugins);
            if (overRosaMode) items.AddRange(overRosaMods.Where(m => ModKey(m) != null));
            return items;
        }

        string FolderListLabel()
        {
            return overRosaMode ? "Plugins and mods in this folder" : "Plugins in this folder";
        }

        // The choices of the folder window: every installed item by name, with its folder when it has another one.
        List<string[]> FolderChoices(string folder, string extra)
        {
            var choices = new List<string[]>();
            foreach (var item in FolderItems().OrderBy(o => ItemName(o), StringComparer.CurrentCultureIgnoreCase)) {
                string key = KeyOf(item), now = folders.FolderOf(key);
                string label = ItemName(item) + (item is OverRosaMod ? "   (mod)" : "") + (now != null && now != folder ? "   (in " + now + ")" : "");
                bool on = (folder != null && now == folder) || key == extra;
                choices.Add(new[] { key, label, on ? "1" : "0" });
            }
            return choices;
        }

        // Makes a folder. A plugin id in `first` starts checked, for the New Folder item of the row menu.
        void NewFolder(string first)
        {
            using (var dialog = new FolderDialog("New Folder", "Create", "", FolderChoices(null, first), n => folders.Problem(n, null), FolderListLabel())) {
                if (dialog.ShowDialog(this) != DialogResult.OK) return;
                folders.Add(dialog.FolderName);
                foreach (string id in dialog.Chosen) folders.Assign(id, dialog.FolderName);
                focusFolder = folders.Find(dialog.FolderName);
            }
            SaveFolders();
            RebuildPlugins();
        }

        void ChooseFolderPlugins(string name)
        {
            using (var dialog = new FolderDialog(name, "Save", null, FolderChoices(name, null), null, FolderListLabel())) {
                if (dialog.ShowDialog(this) != DialogResult.OK) return;
                foreach (var item in FolderItems()) {
                    string key = KeyOf(item);
                    if (dialog.Chosen.Contains(key)) folders.Assign(key, name);
                    else if (folders.FolderOf(key) == name) folders.Assign(key, null);
                }
            }
            focusFolder = name;
            SaveFolders();
            RebuildPlugins();
        }

        void RenameFolder(string name)
        {
            using (var dialog = new FolderDialog("Rename Folder", "Rename", name, null, n => folders.Problem(n, name))) {
                if (dialog.ShowDialog(this) != DialogResult.OK) return;
                folders.Rename(name, dialog.FolderName);
                focusFolder = folders.Find(dialog.FolderName);
            }
            SaveFolders();
            RebuildPlugins();
        }

        void DeleteFolder(string name)
        {
            int count = FolderItems().Count(p => folders.FolderOf(KeyOf(p)) == name);
            string noun = overRosaMode ? "item" : "plugin";
            if (count > 0 && MessageBox.Show(this, "Delete the folder " + name + "? Its " + (count == 1 ? noun + " stays" : count + " " + noun + "s stay") +
                " installed and move to the list without a folder. Nothing else changes.", AppTitle, MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return;
            folders.Delete(name);
            SaveFolders();
            RebuildPlugins();
            message.Text = "The folder " + name + " is deleted.";
        }

        // One window to make a folder, rename it or choose its plugins. A null name hides the name field; null choices hide the list.
        internal sealed class FolderDialog : Form
        {
            internal string FolderName { get; private set; }
            internal readonly List<string> Chosen = new List<string>();
            readonly TextField nameField;
            readonly CheckedListBox list;
            readonly Label problem;
            readonly List<string[]> choices;
            readonly Func<string, string> check;

            // The words over the list name the items of the list: plugins, or plugins and mods.
            internal FolderDialog(string title, string verb, string name, List<string[]> choices, Func<string, string> check, string listLabel = null)
            {
                this.choices = choices; this.check = check;
                if (listLabel == null) listLabel = "Plugins in this folder";
                Text = title;
                StartPosition = FormStartPosition.CenterParent;
                Font = UI.F(9.5f, FontStyle.Regular);
                ClientSize = new Size(440, choices != null ? 480 : 210);
                FormBorderStyle = FormBorderStyle.FixedDialog;
                MaximizeBox = false; MinimizeBox = false; ShowInTaskbar = false; KeyPreview = true;
                var table = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 7, Padding = new Padding(14) };
                table.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
                for (int i = 0; i < 7; i++) table.RowStyles.Add(i == 4 && choices != null ? new RowStyle(SizeType.Percent, 100) : new RowStyle(SizeType.AutoSize));
                var heading = new Label { Text = title, AutoSize = true, UseMnemonic = false, Font = UI.F(12f, FontStyle.Bold), Margin = new Padding(3, 3, 3, 10) };
                table.Controls.Add(heading, 0, 0);
                problem = new Label { Text = "", AutoSize = true, UseMnemonic = false, Tag = "bad", MaximumSize = new Size(400, 0), Margin = new Padding(3, 6, 3, 0) };
                if (name != null) {
                    table.Controls.Add(new Label { Text = "Name", AutoSize = true, UseMnemonic = false, Tag = "muted", Margin = new Padding(3, 0, 3, 4) }, 0, 1);
                    nameField = new TextField(400, false) { Text = name, Margin = new Padding(3, 0, 3, 12), AccessibleName = "Folder name" };
                    nameField.Box.MaxLength = PluginFolders.MaxName;
                    nameField.TextChanged += delegate { problem.Text = ""; };
                    table.Controls.Add(nameField, 0, 2);
                }
                if (choices != null) {
                    table.Controls.Add(new Label { Text = listLabel, AutoSize = true, UseMnemonic = false, Tag = "muted", Margin = new Padding(3, 0, 3, 4) }, 0, 3);
                    list = new CheckedListBox { Dock = DockStyle.Fill, CheckOnClick = true, BorderStyle = BorderStyle.FixedSingle, IntegralHeight = false, AccessibleName = listLabel };
                    foreach (string[] choice in choices) list.Items.Add(choice[1], choice[2] == "1");
                    if (choices.Count == 0) { list.Items.Add("Nothing is installed."); list.Enabled = false; }
                    table.Controls.Add(list, 0, 4);
                }
                table.Controls.Add(problem, 0, 5);
                var actions = new FlowLayoutPanel { AutoSize = true, Dock = DockStyle.Fill, FlowDirection = FlowDirection.RightToLeft, Margin = new Padding(0, 10, 0, 0) };
                var go = new FlatButton(verb) { Kind = "primary" };
                var cancel = new FlatButton("Cancel") { Margin = new Padding(0, 0, 8, 0) };
                cancel.Click += delegate { DialogResult = DialogResult.Cancel; Close(); };
                go.Click += delegate { Finish(); };
                actions.Controls.Add(go);
                actions.Controls.Add(cancel);
                table.Controls.Add(actions, 0, 6);
                Controls.Add(table);
                Skin.Window(this, UI.T);
                HandleCreated += delegate { Skin.Window(this, UI.T); ColorList(); };
                ColorList();
                KeyDown += (sender, e) =>
                {
                    if (e.KeyCode == Keys.Escape) { DialogResult = DialogResult.Cancel; Close(); }
                    else if (e.KeyCode == Keys.Return && nameField != null && nameField.Box.Focused) { e.SuppressKeyPress = true; Finish(); }
                };
                Shown += delegate { if (nameField != null) { nameField.Box.Focus(); nameField.Box.SelectAll(); } };
            }

            void ColorList()
            {
                if (list == null) return;
                list.BackColor = UI.T.Panel;
                list.ForeColor = UI.T.Fg;
            }

            void Finish()
            {
                if (nameField != null) {
                    string why = check == null ? null : check(nameField.Text);
                    if (why != null) { problem.Text = why; return; }
                    FolderName = PluginFolders.CleanName(nameField.Text);
                }
                Chosen.Clear();
                if (list != null)
                    for (int i = 0; i < choices.Count; i++)
                        if (list.GetItemChecked(i)) Chosen.Add(choices[i][0]);
                DialogResult = DialogResult.OK;
                Close();
            }
        }
    }
}
