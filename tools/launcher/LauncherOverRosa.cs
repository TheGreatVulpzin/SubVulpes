// The OverRosa data of the launcher: the option, the mods of the server and the map notice. The controls
// stay in the Server Settings page and in the plugin table. See docs/overrosa-base.md.
using System;
using System.Collections.Generic;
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
        // The default chat text of the holding game. It must match HOLD_TEXT_DEFAULT in src/server/overrosa_glue.c.
        const string OverRosaDefaultHoldingText =
            "Your client is incompatible with this server. Please download the OverRosa client at https://github.com/TheGreatVulpzin/OverRosa";

        internal sealed class OverRosaMod
        {
            public string Folder = "", Id = "", Name = "", Version = "", Mark = "", Address = "", Description = "";
            // Why a mod is not skippable, or where its mark comes from: "map files", "Require All Mods", "mods.ini" or "mod.ini".
            public string Why = "";
            // A locked mark cannot change: a map, or Require All Mods.
            public bool Map, Required, Enabled, Locked;
        }

        readonly List<OverRosaMod> overRosaMods = new List<OverRosaMod>();
        bool overRosaMode;

        string OverRosaOptionFile { get { return Path.Combine(folder, "user", "overrosa.ini"); } }
        string OverRosaPolicyFile { get { return Path.Combine(folder, "overrosa", "host.ini"); } }
        string OverRosaMarksFile { get { return Path.Combine(folder, "overrosa", "mods.ini"); } }
        string OverRosaModsFolder { get { return Path.Combine(folder, "overrosa", "mods"); } }
        string OverRosaOffFolder { get { return Path.Combine(folder, "overrosa", "disabled"); } }

        // ------------------------------------------------------------ the option

        bool ReadOverRosaOption(string key)
        {
            return new KeyFile(OverRosaOptionFile).Get(key, "0") == "1";
        }

        // ------------------------------------------------------------ the mods

        // Reads the marks of overrosa/mods.ini and the folders of overrosa/mods. A folder that no line names keeps
        // the required= of its mod.ini.
        void ReadOverRosaMods()
        {
            overRosaMods.Clear();
            // The waiting changes belong to one server folder. They load again when the folder changes.
            if (!string.Equals(modChangesFolder, folder, StringComparison.OrdinalIgnoreCase)) {
                modChangesFolder = folder;
                freshMods.Clear();
                LoadModChanges();
            }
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
            ReadModFolder(OverRosaModsFolder, true, requireAll, required, optional, addresses);
            ReadModFolder(OverRosaOffFolder, false, requireAll, required, optional, addresses);
        }

        // The mods of one folder. The folder overrosa/mods is on; overrosa/disabled is off.
        void ReadModFolder(string baseFolder, bool enabled, bool requireAll, HashSet<string> required,
            HashSet<string> optional, Dictionary<string, string> addresses)
        {
            if (!Directory.Exists(baseFolder)) return;
            foreach (string dir in Directory.GetDirectories(baseFolder).OrderBy(d => d, StringComparer.OrdinalIgnoreCase)) {
                if ((new DirectoryInfo(dir).Attributes & FileAttributes.ReparsePoint) != 0) continue;
                string ini = Path.Combine(dir, "mod.ini");
                if (!System.IO.File.Exists(ini) || new FileInfo(ini).Length > 65536) continue;
                var manifest = new KeyFile(ini);
                var mod = new OverRosaMod {
                    Folder = Path.GetFileName(dir),
                    Id = manifest.Get("id", Path.GetFileName(dir)),
                    Name = manifest.Get("name", Path.GetFileName(dir)),
                    Version = manifest.Get("version", ""),
                    Description = manifest.Get("description", ""),
                    Enabled = enabled,
                };
                mod.Map = HasMapFiles(dir);
                bool ownerRequired = required.Contains(mod.Folder) || required.Contains(mod.Id);
                bool ownerOptional = optional.Contains(mod.Folder) || optional.Contains(mod.Id);
                bool manifestRequired = manifest.Get("required", "0") == "1";
                if (mod.Map) { mod.Mark = "Required (map)"; mod.Why = "map files"; mod.Locked = true; }
                else if (requireAll) { mod.Mark = "Required (all)"; mod.Why = "Require All Mods"; mod.Locked = true; }
                else if (ownerRequired) { mod.Mark = "Required (owner)"; mod.Why = "mods.ini"; }
                else if (ownerOptional) { mod.Mark = "Optional (owner)"; mod.Why = "mods.ini"; }
                else if (manifestRequired) { mod.Mark = "Required (mod)"; mod.Why = "mod.ini"; }
                else mod.Mark = "Optional";
                mod.Required = mod.Map || requireAll || ownerRequired || (manifestRequired && !ownerOptional);
                string baseAddress;
                mod.Address = addresses.TryGetValue(mod.Folder, out baseAddress) || addresses.TryGetValue(mod.Id, out baseAddress) ? baseAddress : "This server";
                overRosaMods.Add(mod);
            }
        }

        // Moves a mod folder between overrosa/mods and overrosa/disabled. A move is atomic.
        bool MoveModFolder(OverRosaMod mod, bool toDisabled)
        {
            string source = Path.Combine(mod.Enabled ? OverRosaModsFolder : OverRosaOffFolder, mod.Folder);
            string targetFolder = toDisabled ? OverRosaOffFolder : OverRosaModsFolder;
            string target = Path.Combine(targetFolder, mod.Folder);
            if (!Directory.Exists(source) || Directory.Exists(target)) return false;
            try {
                Directory.CreateDirectory(targetFolder);
                Directory.Move(source, target);
                return true;
            } catch (Exception ex) {
                message.Text = "Cannot move the mod: " + ex.Message;
                return false;
            }
        }

        // ------------------------------------------------------------ changes that wait for a start

        // A mod folder never moves while the server runs: the server writes in it and reads it for each join, and
        // a player gets a changed mod only when they join again. A change then waits in overrosa/pending-mods.txt,
        // one line each: a verb (on, off or remove) and a folder name. It runs when the server stops.
        readonly List<string[]> modChanges = new List<string[]>();
        // The folders that an install added while the server ran.
        readonly HashSet<string> freshMods = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        string modChangesFolder;

        string PendingModsFile { get { return Path.Combine(folder, "overrosa", "pending-mods.txt"); } }

        // A folder name that the launcher moves or deletes: plain characters, no path.
        static bool SafeModFolder(string name)
        {
            return name != null && System.Text.RegularExpressions.Regex.IsMatch(name, "^[A-Za-z0-9][A-Za-z0-9._ -]{0,63}$") &&
                   !name.EndsWith(".", StringComparison.Ordinal) && !name.EndsWith(" ", StringComparison.Ordinal);
        }

        void LoadModChanges()
        {
            modChanges.Clear();
            try {
                if (!System.IO.File.Exists(PendingModsFile) || new FileInfo(PendingModsFile).Length > 65536) return;
                foreach (string line in System.IO.File.ReadAllLines(PendingModsFile, Encoding.UTF8)) {
                    string[] f = line.Split('\t');
                    if (f.Length == 2 && (IsStateVerb(f[0]) || IsMarkVerb(f[0])) && SafeModFolder(f[1])) modChanges.Add(f);
                }
            } catch (Exception) { modChanges.Clear(); }
        }

        void SaveModChanges()
        {
            try {
                if (modChanges.Count == 0) { if (System.IO.File.Exists(PendingModsFile)) System.IO.File.Delete(PendingModsFile); return; }
                Directory.CreateDirectory(Path.GetDirectoryName(PendingModsFile));
                System.IO.File.WriteAllLines(PendingModsFile, modChanges.Select(c => c[0] + "\t" + c[1]).ToArray(), Encoding.UTF8);
            } catch (Exception ex) { message.Text = "Cannot save the waiting changes: " + ex.Message; }
        }

        // A state change moves or deletes the folder. A mark change edits overrosa/mods.ini.
        static bool IsStateVerb(string verb) { return verb == "on" || verb == "off" || verb == "remove"; }
        static bool IsMarkVerb(string verb) { return verb == "required" || verb == "optional"; }

        string[] ModChange(OverRosaMod mod)
        {
            return modChanges.LastOrDefault(c => string.Equals(c[1], mod.Folder, StringComparison.OrdinalIgnoreCase));
        }

        string[] ModChange(OverRosaMod mod, bool state)
        {
            return modChanges.LastOrDefault(c => string.Equals(c[1], mod.Folder, StringComparison.OrdinalIgnoreCase) && IsStateVerb(c[0]) == state);
        }

        // True when the mod has a change that the server does not have yet.
        bool ModWaits(OverRosaMod mod)
        {
            return ModChange(mod) != null || freshMods.Contains(mod.Folder);
        }

        // The state that the mod will have after the change: the switch shows it.
        bool ModWillBeOn(OverRosaMod mod)
        {
            string[] change = ModChange(mod, true);
            return change == null || change[0] == "remove" ? mod.Enabled : change[0] == "on";
        }

        // Can the player join without this mod, after the waiting change?
        bool ModSkippable(OverRosaMod mod)
        {
            if (mod.Locked) return false;
            string[] change = ModChange(mod, false);
            return change == null ? !mod.Required : change[0] == "optional";
        }

        // The words of the Info tab: Yes or No, and where the answer comes from.
        string ModSkippableText(OverRosaMod mod)
        {
            string[] change = ModChange(mod, false);
            string why = change != null ? "mods.ini" : mod.Why;
            return (ModSkippable(mod) ? "Yes" : "No") + (why.Length > 0 ? " (" + why + ")" : "");
        }

        // Does a change now when the server is stopped, or puts it in the waiting list when the server runs.
        void RequestModChange(OverRosaMod mod, string verb)
        {
            if (!SafeModFolder(mod.Folder)) { message.Text = "The launcher does not touch the folder " + mod.Folder + "."; return; }
            if (server == null) {
                string problem = ApplyModChange(verb, mod.Folder);
                if (problem != null) message.Text = problem;
                ReadOverRosaMods();
                RebuildPlugins();
                return;
            }
            bool state = IsStateVerb(verb);
            modChanges.RemoveAll(c => string.Equals(c[1], mod.Folder, StringComparison.OrdinalIgnoreCase) && IsStateVerb(c[0]) == state);
            bool same = (verb == "on" && mod.Enabled) || (verb == "off" && !mod.Enabled) ||
                        (verb == "required" && mod.Required) || (verb == "optional" && !mod.Required);
            if (!same) modChanges.Add(new[] { verb, mod.Folder });
            SaveModChanges();
            message.Text = same ? "The change is cancelled." : "The change waits for the next start of the server.";
            RebuildPlugins();
        }

        // Writes the owner mark of one mod in overrosa/mods.ini: the folder joins the list of its kind, and leaves the other list.
        void SetOwnerMark(string name, bool required)
        {
            Directory.CreateDirectory(Path.GetDirectoryName(OverRosaMarksFile));
            var lines = new List<string>(System.IO.File.Exists(OverRosaMarksFile) ? System.IO.File.ReadAllLines(OverRosaMarksFile, Encoding.Default) : new string[0]);
            string target = required ? "required" : "optional";
            bool added = false;
            for (int i = 0; i < lines.Count; i++) {
                string line = lines[i].Trim();
                int at = line.IndexOf('=');
                if (line.Length == 0 || line[0] == '#' || line[0] == ';' || at < 1) continue;
                string key = line.Substring(0, at).Trim().ToLowerInvariant();
                if (key != "required" && key != "optional") continue;
                var ids = SplitList(line.Substring(at + 1)).Where(id => !string.Equals(id, name, StringComparison.OrdinalIgnoreCase)).ToList();
                if (key == target && !added) { ids.Add(name); added = true; }
                lines[i] = ids.Count == 0 ? null : key + "=" + string.Join(",", ids.ToArray());
            }
            lines.RemoveAll(l => l == null);
            if (!added) lines.Add(target + "=" + name);
            System.IO.File.WriteAllLines(OverRosaMarksFile, lines.ToArray(), Encoding.Default);
        }

        // Reads and writes the require_all line of overrosa/mods.ini.
        bool ReadRequireAll()
        {
            return MarkLines().Any(l => l.Substring(0, l.IndexOf('=')).Trim().ToLowerInvariant() == "require_all" && l.Substring(l.IndexOf('=') + 1).Trim() == "1");
        }

        void WriteRequireAll(bool on)
        {
            Directory.CreateDirectory(Path.GetDirectoryName(OverRosaMarksFile));
            var lines = new List<string>(System.IO.File.Exists(OverRosaMarksFile) ? System.IO.File.ReadAllLines(OverRosaMarksFile, Encoding.Default) : new string[0]);
            bool found = false;
            for (int i = 0; i < lines.Count; i++) {
                string line = lines[i].Trim();
                int at = line.IndexOf('=');
                if (line.Length == 0 || line[0] == '#' || line[0] == ';' || at < 1) continue;
                if (line.Substring(0, at).Trim().ToLowerInvariant() != "require_all") continue;
                lines[i] = "require_all=" + (on ? "1" : "0");
                found = true;
            }
            if (!found) {
                if (!on) return;
                lines.Add("require_all=1");
            }
            System.IO.File.WriteAllLines(OverRosaMarksFile, lines.ToArray(), Encoding.Default);
        }

        // What a mod brings, by the kind of its files. The Scope names the areas and their file types. Every other
        // file type goes to Other, with no limit, so that a hidden file shows. A program or a script, a link and a
        // folder that cannot be read are dangerous.
        internal sealed class ModContentInfo
        {
            public string Scope = "", Other = "";
            public bool Dangerous;
        }

        static readonly HashSet<string> RiskyExtensions = new HashSet<string> {
            ".dll", ".exe", ".bat", ".cmd", ".com", ".scr", ".msi", ".ps1", ".vbs", ".vbe", ".js", ".jse", ".wsf", ".lua",
            ".py", ".sh", ".jar", ".lnk", ".hta", ".cpl", ".reg" };

        static ModContentInfo ModContent(string root)
        {
            var map = new SortedSet<string>(StringComparer.Ordinal);
            var models = new SortedSet<string>(StringComparer.Ordinal);
            var textures = new SortedSet<string>(StringComparer.Ordinal);
            var sounds = new SortedSet<string>(StringComparer.Ordinal);
            var other = new SortedSet<string>(StringComparer.Ordinal);
            bool dangerous = false;
            string basePath = Path.GetFullPath(root).TrimEnd(Path.DirectorySeparatorChar);
            var pending = new Stack<string>();
            pending.Push(basePath);
            while (pending.Count > 0) {
                string dir = pending.Pop();
                try {
                    foreach (string file in Directory.GetFiles(dir)) {
                        string path = file.Substring(basePath.Length).TrimStart(Path.DirectorySeparatorChar).Replace('\\', '/').ToLowerInvariant();
                        // The server writes urls.txt in the folder of a mod. The manifest is not a file of the game.
                        if (path == "mod.ini" || path == "urls.txt") continue;
                        if ((System.IO.File.GetAttributes(file) & FileAttributes.ReparsePoint) != 0) { other.Add("(link)"); dangerous = true; continue; }
                        string extension = Path.GetExtension(file).ToLowerInvariant();
                        if (path == "data/city.sbc" || (extension == ".sbb" && path.StartsWith("data/building/", StringComparison.Ordinal)) ||
                            (extension == ".sbl" && path.StartsWith("data/block/", StringComparison.Ordinal))) map.Add(extension);
                        else if (extension == ".csm") models.Add(extension);
                        else if (extension == ".png") textures.Add(extension);
                        else if (extension == ".wav" || extension == ".ogg") sounds.Add(extension);
                        else {
                            other.Add(extension.Length == 0 ? "(no extension)" : extension);
                            if (extension.Length == 0 || RiskyExtensions.Contains(extension)) dangerous = true;
                        }
                    }
                    foreach (string sub in Directory.GetDirectories(dir)) {
                        if ((new DirectoryInfo(sub).Attributes & FileAttributes.ReparsePoint) == 0) pending.Push(sub);
                        else { other.Add("(link)"); dangerous = true; }
                    }
                } catch (Exception) { other.Add("(unreadable)"); dangerous = true; }
            }
            var parts = new List<string>();
            if (map.Count > 0) parts.Add("Map (" + string.Join(", ", map.ToArray()) + ")");
            if (models.Count > 0) parts.Add("3D models (" + string.Join(", ", models.ToArray()) + ")");
            if (textures.Count > 0) parts.Add("Textures (" + string.Join(", ", textures.ToArray()) + ")");
            if (sounds.Count > 0) parts.Add("Sounds (" + string.Join(", ", sounds.ToArray()) + ")");
            return new ModContentInfo { Scope = string.Join(", ", parts.ToArray()), Other = string.Join(", ", other.ToArray()), Dangerous = dangerous };
        }

        // One change on the disk. Returns a text for the problem, or null.
        string ApplyModChange(string verb, string name)
        {
            if (!SafeModFolder(name)) return "The launcher does not touch the folder " + name + ".";
            string on = Path.Combine(OverRosaModsFolder, name), off = Path.Combine(OverRosaOffFolder, name);
            try {
                if (IsMarkVerb(verb)) { SetOwnerMark(name, verb == "required"); return null; }
                if (verb == "remove") {
                    string dir = Directory.Exists(on) ? on : Directory.Exists(off) ? off : null;
                    return dir == null ? null : RemoveModFolder(dir);
                }
                string from = verb == "on" ? off : on, to = verb == "on" ? on : off;
                if (!Directory.Exists(from)) return null;
                if (Directory.Exists(to)) return "A folder named " + name + " is already in " + Path.GetFileName(Path.GetDirectoryName(to)) + ".";
                Directory.CreateDirectory(Path.GetDirectoryName(to));
                Directory.Move(from, to);
                return null;
            } catch (Exception ex) {
                return "Cannot change the mod " + name + ": " + ex.Message;
            }
        }

        // Deletes a mod folder. It refuses a folder with a link inside: a delete must never follow a link out of the mods.
        string RemoveModFolder(string dir)
        {
            string full = Path.GetFullPath(dir);
            bool inside = new[] { OverRosaModsFolder, OverRosaOffFolder }.Any(root =>
                string.Equals(Path.GetDirectoryName(full), Path.GetFullPath(root).TrimEnd(Path.DirectorySeparatorChar), StringComparison.OrdinalIgnoreCase));
            if (!inside) return "The folder " + dir + " is not inside the mods.";
            var pending = new Stack<string>();
            pending.Push(full);
            while (pending.Count > 0) {
                string at = pending.Pop();
                if ((new DirectoryInfo(at).Attributes & FileAttributes.ReparsePoint) != 0) return "The folder " + Path.GetFileName(dir) + " has a link inside. Delete it by hand.";
                foreach (string file in Directory.GetFiles(at))
                    if ((System.IO.File.GetAttributes(file) & FileAttributes.ReparsePoint) != 0) return "The folder " + Path.GetFileName(dir) + " has a link inside. Delete it by hand.";
                foreach (string sub in Directory.GetDirectories(at)) pending.Push(sub);
            }
            Directory.Delete(full, true);
            return null;
        }

        // Runs the waiting changes. The server is stopped when this runs.
        void ApplyPendingMods()
        {
            freshMods.Clear();
            if (modChanges.Count == 0) return;
            var work = modChanges.ToList();
            modChanges.Clear();
            SaveModChanges();
            var problems = new List<string>();
            foreach (string[] change in work) {
                string problem = ApplyModChange(change[0], change[1]);
                if (problem != null) problems.Add(problem);
            }
            ReadOverRosaMods();
            RebuildPlugins();
            if (problems.Count > 0) message.Text = problems[0];
        }

        // Turns a mod on or off. The server reads the folder at its next start.
        void ToggleOverRosaMod(OverRosaMod mod)
        {
            RequestModChange(mod, ModWillBeOn(mod) ? "off" : "on");
        }

        // Deletes a mod after the owner confirms.
        void UninstallOverRosaMod(OverRosaMod mod)
        {
            bool running = server != null;
            string text = "Uninstall " + mod.Name + "? Its folder is deleted" + (running ? " at the next start of the server" : "") + ". This cannot be undone.";
            if (MessageBox.Show(this, text, AppTitle, MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return;
            RequestModChange(mod, "remove");
            if (!running) message.Text = mod.Name + " is uninstalled.";
        }

        // Right click on a mod.
        void ModRowMenu(OverRosaMod mod)
        {
            var menu = Dropdown.Menu();
            var toggle = MenuItem(ModWillBeOn(mod) ? "Turn off" : "Turn on");
            var copy = MenuItem("Copy ID");
            var uninstall = MenuItem("Uninstall…");
            toggle.Click += delegate { ToggleOverRosaMod(mod); };
            copy.Click += delegate { Clipboard.SetText(mod.Id); message.Text = "Copied: " + mod.Id; };
            uninstall.Click += delegate { UninstallOverRosaMod(mod); };
            menu.Items.Add(toggle);
            if (ModChange(mod) != null) {
                var cancel = MenuItem("Cancel the Change");
                cancel.Click += delegate { modChanges.RemoveAll(c => string.Equals(c[1], mod.Folder, StringComparison.OrdinalIgnoreCase)); SaveModChanges(); RebuildPlugins(); };
                menu.Items.Add(cancel);
            }
            menu.Items.Add(new ToolStripSeparator());
            menu.Items.Add(copy);
            menu.Items.Add(uninstall);
            menu.Show(Cursor.Position);
        }

        // The text of the install button. With OverRosa compatibility on, the same button takes a mod too.
        string InstallLabel()
        {
            return overRosaMode ? "Install Plugin/Mod…" : "Install Plugin…";
        }

        // One button and one file picker for both kinds. A .svmod is a mod (only with OverRosa compatibility on).
        // Any other file is a plugin package.
        async Task InstallFromFile()
        {
            if (pluginBusy || updating) return;
            string file;
            string filter = overRosaMode ? "Plugin or mod (*.svplugin;*.svmod;*.zip)|*.svplugin;*.svmod;*.zip"
                                         : "Plugin package (*.svplugin;*.zip)|*.svplugin;*.zip";
            using (var dialog = new OpenFileDialog { Filter = filter, Title = overRosaMode ? "Install a plugin or a mod" : "Install a plugin" }) {
                if (dialog.ShowDialog(this) != DialogResult.OK) return;
                file = dialog.FileName;
            }
            if (overRosaMode && Path.GetExtension(file).Equals(".svmod", StringComparison.OrdinalIgnoreCase)) await InstallMod(file);
            else await InstallPlugin(file);
        }

        // Installs a .svmod into overrosa/mods with the server tool. The server must be stopped.
        async Task InstallMod(string file)
        {
            if (pluginBusy || updating) return;
            pluginBusy = true;
            SetState(serverState);
            try {
                message.Text = "Unpacking the mod...";
                string selectedFolder = folder;
                ReadOverRosaMods();
                var before = new HashSet<string>(overRosaMods.Select(m => m.Folder), StringComparer.OrdinalIgnoreCase);
                await Task.Run(() => RunPluginTool(selectedFolder, "--mod-unpack " + QuoteProcessArgument(file), 60000));
                if (selectedFolder != folder) return;
                ReadOverRosaMods();
                // A new folder does not disturb a running server, and the server lists it at its next start.
                if (server != null)
                    foreach (var m in overRosaMods) if (!before.Contains(m.Folder)) freshMods.Add(m.Folder);
                RebuildPlugins();
                message.Text = server != null ? "The mod is installed. The server lists it at its next start." : "The mod is installed. Its switch in the list turns it on or off.";
            } catch (Exception ex) {
                message.Text = "Cannot install the mod: " + ex.Message;
            } finally {
                pluginBusy = false;
                SetState(serverState);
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
    }
}
