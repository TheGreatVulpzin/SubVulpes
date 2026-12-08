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
            public string Folder = "", Id = "", Name = "", Version = "", Mark = "", Address = "";
            public bool Map, Required, Enabled;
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
                    Enabled = enabled,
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
                    if (f.Length == 2 && (f[0] == "on" || f[0] == "off" || f[0] == "remove") && SafeModFolder(f[1])) modChanges.Add(f);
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

        string[] ModChange(OverRosaMod mod)
        {
            return modChanges.LastOrDefault(c => string.Equals(c[1], mod.Folder, StringComparison.OrdinalIgnoreCase));
        }

        // True when the mod has a change that the server does not have yet.
        bool ModWaits(OverRosaMod mod)
        {
            return ModChange(mod) != null || freshMods.Contains(mod.Folder);
        }

        // The state that the mod will have after the change: the switch shows it.
        bool ModWillBeOn(OverRosaMod mod)
        {
            string[] change = ModChange(mod);
            return change == null || change[0] == "remove" ? mod.Enabled : change[0] == "on";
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
            modChanges.RemoveAll(c => string.Equals(c[1], mod.Folder, StringComparison.OrdinalIgnoreCase));
            bool same = (verb == "on" && mod.Enabled) || (verb == "off" && !mod.Enabled);
            if (!same) modChanges.Add(new[] { verb, mod.Folder });
            SaveModChanges();
            message.Text = same ? "The change is cancelled." : "The change waits for the next start of the server.";
            RebuildPlugins();
        }

        // One change on the disk. Returns a text for the problem, or null.
        string ApplyModChange(string verb, string name)
        {
            if (!SafeModFolder(name)) return "The launcher does not touch the folder " + name + ".";
            string on = Path.Combine(OverRosaModsFolder, name), off = Path.Combine(OverRosaOffFolder, name);
            try {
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

        // The short mark of a mod for the Required column: why the player must have it, or No.
        static string ModRequirement(OverRosaMod mod)
        {
            if (mod.Map) return "Map";
            if (mod.Mark.Contains("(all)")) return "All";
            if (mod.Mark.Contains("(owner)")) return "Owner";
            if (mod.Mark.Contains("(mod)")) return "Manifest";
            return "No";
        }
    }
}
