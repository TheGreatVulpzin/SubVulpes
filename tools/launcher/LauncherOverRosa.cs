// The OverRosa data of the launcher: the option, the mods of the server and the map notice. The controls
// stay in the Server Settings page and in the plugin table. See docs/overrosa-base.md.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading.Tasks;
using System.Windows.Forms;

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

        // Turns a mod on or off by moving its folder between overrosa/mods and overrosa/disabled. A move is
        // atomic, and the server reads the folder at the next start.
        void ToggleOverRosaMod(OverRosaMod mod)
        {
            if (server != null) { message.Text = "Stop the server before you turn a mod on or off."; return; }
            string source = Path.Combine(mod.Enabled ? OverRosaModsFolder : OverRosaOffFolder, mod.Folder);
            string targetFolder = mod.Enabled ? OverRosaOffFolder : OverRosaModsFolder;
            string target = Path.Combine(targetFolder, mod.Folder);
            if (!Directory.Exists(source)) {
                message.Text = "The folder of " + mod.Name + " is gone.";
                ReadOverRosaMods();
                RebuildPlugins();
                return;
            }
            if (Directory.Exists(target)) { message.Text = "A folder named " + mod.Folder + " is already in " + Path.GetFileName(targetFolder) + "."; return; }
            try {
                Directory.CreateDirectory(targetFolder);
                Directory.Move(source, target);
            } catch (Exception ex) {
                message.Text = "Cannot move the mod: " + ex.Message;
                return;
            }
            message.Text = mod.Name + " is " + (mod.Enabled ? "off" : "on") + " at the next start of the server.";
            ReadOverRosaMods();
            RebuildPlugins();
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
            if (server != null) { message.Text = "Stop the server before you install a mod."; return; }
            pluginBusy = true;
            SetState(serverState);
            try {
                message.Text = "Unpacking the mod...";
                string selectedFolder = folder;
                await Task.Run(() => RunPluginTool(selectedFolder, "--mod-unpack " + QuoteProcessArgument(file), 60000));
                if (selectedFolder != folder) return;
                ReadOverRosaMods();
                RebuildPlugins();
                message.Text = "The mod is installed. Its switch in the list turns it on or off.";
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
