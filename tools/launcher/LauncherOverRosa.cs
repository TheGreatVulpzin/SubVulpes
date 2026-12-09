// The OverRosa data of the launcher: the option, the mods of the server and the map notice. The controls
// stay in the Server Settings page and in the plugin table. See docs/overrosa-base.md.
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
        // The default chat text of the holding game. It must match HOLD_TEXT_DEFAULT in src/server/overrosa_glue.c.
        const string OverRosaDefaultHoldingText =
            "Your client is incompatible with this server. Please download the OverRosa client at https://github.com/TheGreatVulpzin/OverRosa";

        internal sealed class OverRosaMod
        {
            public string Folder = "", Id = "", Name = "", Version = "", Mark = "", Address = "", Description = "", Author = "";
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
            modContent.Clear();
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
                    Author = manifest.Get("author", ""),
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

        // Sorts the files of a mod by their kind. The folder of an installed mod and the table of a package both use it,
        // so the card of an install shows the same answer as the Info tab after the install.
        sealed class ModScan
        {
            readonly SortedSet<string> map = new SortedSet<string>(StringComparer.Ordinal);
            readonly SortedSet<string> models = new SortedSet<string>(StringComparer.Ordinal);
            readonly SortedSet<string> textures = new SortedSet<string>(StringComparer.Ordinal);
            readonly SortedSet<string> sounds = new SortedSet<string>(StringComparer.Ordinal);
            readonly SortedSet<string> other = new SortedSet<string>(StringComparer.Ordinal);
            bool dangerous;

            // A file by its path in the mod, with forward slashes. The server writes urls.txt in the folder of a mod,
            // and the manifest is not a file of the game, so neither counts.
            public void Add(string relativePath)
            {
                string path = relativePath.ToLowerInvariant();
                if (path == "mod.ini" || path == "urls.txt") return;
                string extension = Path.GetExtension(path);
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

            // Something that cannot be listed: a link, or a folder that cannot be read.
            public void Mark(string what)
            {
                other.Add(what);
                dangerous = true;
            }

            public ModContentInfo Result()
            {
                var parts = new List<string>();
                if (map.Count > 0) parts.Add("Map (" + string.Join(", ", map.ToArray()) + ")");
                if (models.Count > 0) parts.Add("3D models (" + string.Join(", ", models.ToArray()) + ")");
                if (textures.Count > 0) parts.Add("Textures (" + string.Join(", ", textures.ToArray()) + ")");
                if (sounds.Count > 0) parts.Add("Sounds (" + string.Join(", ", sounds.ToArray()) + ")");
                return new ModContentInfo { Scope = string.Join(", ", parts.ToArray()), Other = string.Join(", ", other.ToArray()), Dangerous = dangerous };
            }
        }

        static ModContentInfo ModContent(string root)
        {
            var scan = new ModScan();
            string basePath = Path.GetFullPath(root).TrimEnd(Path.DirectorySeparatorChar);
            var pending = new Stack<string>();
            pending.Push(basePath);
            while (pending.Count > 0) {
                string dir = pending.Pop();
                try {
                    foreach (string file in Directory.GetFiles(dir)) {
                        string path = file.Substring(basePath.Length).TrimStart(Path.DirectorySeparatorChar).Replace('\\', '/');
                        if ((System.IO.File.GetAttributes(file) & FileAttributes.ReparsePoint) != 0) {
                            if (!path.Equals("mod.ini", StringComparison.OrdinalIgnoreCase) && !path.Equals("urls.txt", StringComparison.OrdinalIgnoreCase)) scan.Mark("(link)");
                            continue;
                        }
                        scan.Add(path);
                    }
                    foreach (string sub in Directory.GetDirectories(dir)) {
                        if ((new DirectoryInfo(sub).Attributes & FileAttributes.ReparsePoint) == 0) pending.Push(sub);
                        else scan.Mark("(link)");
                    }
                } catch (Exception) { scan.Mark("(unreadable)"); }
            }
            return scan.Result();
        }

        // What a .svmod file holds, read from its header and its table. The card of an install shows it before anything is written.
        // The format is the one of src/plugins/svmod.c. The server tool checks every limit again when it unpacks.
        internal sealed class ModPackage
        {
            public string Id = "", Name = "", Version = "", Author = "", Description = "";
            public bool ManifestRequired;
            public int Files;
            public long Bytes;
            public ModContentInfo Content;
        }

        const uint ModMagic = 0x444d5653, ModFormatVersion = 1;
        const int ModMaxEntries = 4096, ModMaxName = 512;
        const long ModMaxFile = 16L * 1024 * 1024, ModMaxTotal = 256L * 1024 * 1024;

        static uint ReadUInt(byte[] data, int at)
        {
            return (uint)(data[at] | (data[at + 1] << 8) | (data[at + 2] << 16) | (data[at + 3] << 24));
        }

        // Reads a package. It throws an IOException with the reason when the file is not a valid package.
        internal static ModPackage ReadModPackage(string file)
        {
            var info = new FileInfo(file);
            if (!info.Exists) throw new IOException("The file does not exist.");
            if (info.Length < 16 || info.Length > ModMaxTotal + 4 * 1024 * 1024) throw new IOException("The file is too small or too big for a mod.");
            byte[] data = System.IO.File.ReadAllBytes(file);
            if (ReadUInt(data, 0) != ModMagic || ReadUInt(data, 4) != ModFormatVersion || ReadUInt(data, 12) != 0)
                throw new IOException("The file is not a mod package.");
            uint count = ReadUInt(data, 8);
            if (count < 1 || count > ModMaxEntries) throw new IOException("The package has a bad number of files.");
            var names = new List<string>();
            var sizes = new List<long>();
            long total = 0;
            int at = 16;
            for (uint i = 0; i < count; i++) {
                if ((long)at + 4 > data.Length) throw new IOException("The table of the package is cut short.");
                long nameLength = ReadUInt(data, at);
                at += 4;
                if (nameLength < 1 || nameLength > ModMaxName || (long)at + nameLength + 4 + 32 > data.Length) throw new IOException("The package has a bad file name.");
                string name = Encoding.UTF8.GetString(data, at, (int)nameLength);
                at += (int)nameLength;
                long size = ReadUInt(data, at);
                at += 4 + 32;
                if (size > ModMaxFile) throw new IOException("The package has a file above 16 MiB.");
                total += size;
                if (total > ModMaxTotal) throw new IOException("The package is above 256 MiB.");
                names.Add(name);
                sizes.Add(size);
            }
            if ((long)at != data.Length - total) throw new IOException("The package has a bad size.");
            int ini = names.IndexOf("mod.ini");
            if (ini < 0) throw new IOException("The package has no mod.ini.");
            long start = data.Length - total;
            for (int i = 0; i < ini; i++) start += sizes[i];
            if (sizes[ini] > 65536) throw new IOException("The mod.ini of the package is too big.");
            string manifest = Encoding.UTF8.GetString(data, (int)start, (int)sizes[ini]);
            var package = new ModPackage { Files = names.Count, Bytes = total };
            var lines = manifest.Replace("\r\n", "\n").Replace('\r', '\n').Split('\n');
            // The server takes the first id= line at the start of a line. The other keys are read like the launcher reads them.
            foreach (string line in lines) if (package.Id.Length == 0 && line.StartsWith("id=", StringComparison.Ordinal)) package.Id = line.Substring(3).Trim();
            foreach (string line in lines) {
                int equal = line.IndexOf('=');
                if (equal < 1) continue;
                string key = line.Substring(0, equal).Trim().ToLowerInvariant(), value = line.Substring(equal + 1).Trim();
                if (key == "name" && package.Name.Length == 0) package.Name = value;
                else if (key == "version" && package.Version.Length == 0) package.Version = value;
                else if (key == "author" && package.Author.Length == 0) package.Author = value;
                else if (key == "description" && package.Description.Length == 0) package.Description = value;
                else if (key == "required") package.ManifestRequired = value == "1";
            }
            if (package.Id.Length == 0 || !SafeModFolder(package.Id)) throw new IOException("The mod id is missing or not valid.");
            if (package.Name.Length == 0) package.Name = package.Id;
            var scan = new ModScan();
            foreach (string name in names) scan.Add(name);
            package.Content = scan.Result();
            return package;
        }

        // The folder of a mod on the disk, in overrosa/mods or in overrosa/disabled.
        string ModDirectory(OverRosaMod m)
        {
            return Path.Combine(m.Enabled ? OverRosaModsFolder : OverRosaOffFolder, m.Folder);
        }

        // The content of the mods, by folder. A scan of a big mod takes time, so it runs in the background and the
        // table draws again when it ends. ReadOverRosaMods clears the list, so the next scan sees the files again.
        readonly Dictionary<string, ModContentInfo> modContent = new Dictionary<string, ModContentInfo>(StringComparer.OrdinalIgnoreCase);
        bool modContentBusy;

        // The content of a mod, or null while the scan has not ended.
        ModContentInfo CachedModContent(OverRosaMod m)
        {
            ModContentInfo info;
            return modContent.TryGetValue(ModDirectory(m), out info) ? info : null;
        }

        void LoadModContent()
        {
            if (modContentBusy || !overRosaMode) return;
            var todo = overRosaMods.Select(m => ModDirectory(m)).Where(d => !modContent.ContainsKey(d)).ToList();
            if (todo.Count == 0) return;
            modContentBusy = true;
            string owner = folder;
            Task.Run(() => {
                var found = new List<KeyValuePair<string, ModContentInfo>>();
                foreach (string dir in todo) found.Add(new KeyValuePair<string, ModContentInfo>(dir, ModContent(dir)));
                try {
                    BeginInvoke((Action)delegate {
                        modContentBusy = false;
                        // The server folder may have changed during the scan. Then the results belong to the old folder.
                        if (owner != folder) return;
                        foreach (var pair in found) modContent[pair.Key] = pair.Value;
                        RebuildPlugins();
                    });
                } catch (Exception) { modContentBusy = false; }
            });
        }

        // The risk of a mod, in the levels of a plugin. Only known file types: low. Another type: high.
        // A program, a script, a link or an unreadable folder: highest. Null while the scan has not ended.
        string ModRisk(OverRosaMod m)
        {
            ModContentInfo info = CachedModContent(m);
            return info == null ? null : ContentRisk(info);
        }

        static string ContentRisk(ModContentInfo info)
        {
            return info.Dangerous ? "highest" : info.Other.Length > 0 ? "high" : "low";
        }

        static string ModRiskText(string level)
        {
            return level == "highest" ? "Dangerous" : Capital(level);
        }

        // The words of the Source column: the folder of the server, or the address of a repository.
        static string ModSource(OverRosaMod m)
        {
            return m.Address == "This server" ? "Local" : "GitHub";
        }

        // The key of an item in the folders of the table: the id of a plugin, or "mod:" and the folder of a mod.
        // A mod folder that the launcher does not touch has no key, so it cannot go into a folder.
        const string ModKeyPrefix = "mod:";

        static string ModKey(OverRosaMod m)
        {
            return SafeModFolder(m.Folder) ? ModKeyPrefix + m.Folder : null;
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
            var toggle = MenuItem(ModWillBeOn(mod) ? "Disable" : "Enable");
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
            menu.Items.Add(MoveMenu(ModKey(mod), menu));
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

        static string FormatBytes(long bytes)
        {
            if (bytes < 1024) return bytes + " bytes";
            if (bytes < 1024 * 1024) return (bytes / 1024.0).ToString("0.#", System.Globalization.CultureInfo.InvariantCulture) + " KB";
            return (bytes / 1048576.0).ToString("0.#", System.Globalization.CultureInfo.InvariantCulture) + " MB";
        }

        // The card of a mod install. It shows what the package holds before anything is written, like the review of a plugin.
        // A package with the id of an installed mod replaces that mod.
        internal sealed class ModApprovalDialog : Form
        {
            internal readonly FlatButton ApproveButton;

            internal ModApprovalDialog(ModPackage package, OverRosaMod existing)
            {
                Text = existing == null ? "Mod Installation" : "Mod Replacement";
                StartPosition = FormStartPosition.CenterParent;
                Font = UI.F(9.5f, FontStyle.Regular);
                ClientSize = new Size(700, 500); MinimumSize = new Size(600, 420);
                MaximizeBox = false; MinimizeBox = false; ShowInTaskbar = false; KeyPreview = true;
                var table = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 4, Padding = new Padding(12) };
                table.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
                for (int i = 0; i < 4; i++) table.RowStyles.Add(new RowStyle(i == 2 ? SizeType.Percent : SizeType.AutoSize, i == 2 ? 100 : 0));
                table.Controls.Add(new Label { Text = package.Name + " (" + package.Id + ")", AutoSize = true, Font = UI.F(12f, FontStyle.Bold),
                    MaximumSize = new Size(650, 0), UseMnemonic = false, Margin = new Padding(3, 3, 3, 8) }, 0, 0);
                string version = existing == null ? "Version " + (package.Version.Length > 0 ? package.Version : "Not Stated") :
                    "Version " + (existing.Version.Length > 0 ? existing.Version : "Not Stated") + " to " + (package.Version.Length > 0 ? package.Version : "Not Stated");
                string details = (package.Description.Length == 0 ? "" : package.Description + "\r\n") +
                    "Author: " + (package.Author.Length == 0 ? "Not Stated" : package.Author) + "\r\n" + version +
                    "\r\n" + package.Files + (package.Files == 1 ? " file, " : " files, ") + FormatBytes(package.Bytes);
                table.Controls.Add(new Label { Text = details, AutoSize = true, MaximumSize = new Size(650, 0), UseMnemonic = false, Margin = new Padding(3, 3, 3, 8) }, 0, 1);
                var review = new RichTextBox { ReadOnly = true, Dock = DockStyle.Fill, Tag = "doc", BorderStyle = BorderStyle.None, DetectUrls = false,
                    Name = "modReview", AccessibleName = "What the mod holds" };
                table.Controls.Add(review, 0, 2);
                var actions = new FlowLayoutPanel { AutoSize = true, Dock = DockStyle.Fill, FlowDirection = FlowDirection.RightToLeft, Margin = new Padding(0, 10, 0, 0) };
                ApproveButton = new FlatButton(existing == null ? "Install" : "Replace") { Kind = "primary", Name = "installMod" };
                var cancel = new FlatButton("Cancel") { Margin = new Padding(0, 0, 8, 0) };
                cancel.Click += delegate { DialogResult = DialogResult.Cancel; Close(); };
                ApproveButton.Click += delegate { DialogResult = DialogResult.OK; Close(); };
                actions.Controls.Add(ApproveButton);
                actions.Controls.Add(cancel);
                table.Controls.Add(actions, 0, 3);
                Controls.Add(table);
                Skin.Window(this, UI.T);
                HandleCreated += delegate { Skin.Window(this, UI.T); };
                Action<Color, string> line = (color, text) => { review.SelectionColor = color; review.AppendText(text + "\r\n\r\n"); };
                ModContentInfo content = package.Content;
                line(UI.T.Fg, "Scope: " + (content.Scope.Length > 0 ? content.Scope : "None"));
                if (content.Other.Length > 0)
                    line(content.Dangerous ? UI.T.Bad : UI.T.Warn, "Other: " + content.Other +
                        (content.Dangerous ? ". The mod holds a program, a script, a link or a file with no extension." : ". The game does not use these files."));
                if (content.Scope.Length > 0 || content.Other.Length > 0)
                    line(UI.T.Warn, "Replace Game Files: the files of the mod replace files of the game on the client of each player.");
                if (content.Scope.StartsWith("Map", StringComparison.Ordinal) || content.Scope.Contains(", Map"))
                    line(UI.T.Warn, "This mod replaces the map. A player cannot join without it.");
                line(UI.T.Fg, package.ManifestRequired ? "The mod.ini marks the mod as required." : "The mod.ini does not mark the mod as required.");
                if (existing != null)
                    line(UI.T.Warn, "The folder of the installed mod is deleted and the files of this package take its place. " +
                        (existing.Enabled ? "The mod stays on." : "The mod stays off."));
                review.SelectionStart = 0; review.SelectionLength = 0;
                KeyDown += (sender, e) => { if (e.KeyCode == Keys.Escape) { DialogResult = DialogResult.Cancel; Close(); } };
            }
        }

        // Installs a .svmod into overrosa/mods with the server tool. The card shows the content first. A package whose id
        // is the id of an installed mod replaces it, when the server is stopped.
        // A package from the Workshop names the mod that the catalog promised (expectedId). Another id is refused.
        async Task InstallMod(string file, string expectedId = null)
        {
            if (pluginBusy || updating) return;
            ModPackage package;
            try { package = await Task.Run(() => ReadModPackage(file)); }
            catch (Exception ex) { message.Text = "Cannot read the mod: " + ex.Message; return; }
            if (expectedId != null && !string.Equals(package.Id, expectedId, StringComparison.OrdinalIgnoreCase)) {
                message.Text = "The package holds the mod " + package.Id + ", not " + expectedId + ". The launcher refuses it.";
                return;
            }
            ReadOverRosaMods();
            OverRosaMod existing = overRosaMods.FirstOrDefault(m => string.Equals(m.Folder, package.Id, StringComparison.OrdinalIgnoreCase));
            if (existing != null && server != null) { message.Text = "Stop the server to replace the mod " + existing.Name + "."; return; }
            using (var card = new ModApprovalDialog(package, existing))
                if (card.ShowDialog(this) != DialogResult.OK) return;
            if (pluginBusy || updating) return;
            pluginBusy = true;
            SetState(serverState);
            try {
                message.Text = "Unpacking the mod...";
                string selectedFolder = folder;
                bool wasOff = existing != null && !existing.Enabled;
                if (existing != null) {
                    string problem = RemoveModFolder(ModDirectory(existing));
                    if (problem != null) { message.Text = "Cannot replace the mod: " + problem; return; }
                    ReadOverRosaMods();
                }
                var before = new HashSet<string>(overRosaMods.Select(m => m.Folder), StringComparer.OrdinalIgnoreCase);
                await Task.Run(() => RunPluginTool(selectedFolder, "--mod-unpack " + QuoteProcessArgument(file), 60000));
                if (selectedFolder != folder) return;
                ReadOverRosaMods();
                // A replaced mod that was off stays off.
                if (wasOff) {
                    OverRosaMod fresh = overRosaMods.FirstOrDefault(m => string.Equals(m.Folder, package.Id, StringComparison.OrdinalIgnoreCase));
                    if (fresh != null && fresh.Enabled && MoveModFolder(fresh, true)) ReadOverRosaMods();
                }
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
