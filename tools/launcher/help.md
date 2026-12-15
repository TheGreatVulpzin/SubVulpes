# Getting Started
This launcher starts and watches your SubVulpes server.
## First start
- Put the launcher in the server folder, next to `subvulpes_server.exe`.
- Open **Settings**. Set a name and an admin password.
- Go to **Server** and press **Start**.
## Join the game
Players join with the address of your computer and the port in **Settings**. Forward the UDP port on your router.
## Admin password
In the game, type `/admin` and the password in the chat. Keep the password private.

# The Server Page
The top row shows the state of the server and the buttons.
- **Start** starts the server.
- **Stop** asks the server to save and close.
- **Restart** stops the server and starts it again.
- **Kill** ends the server at once. Use it only if Stop does not work.
## Tick rate
The server runs about 60 ticks per second. A much lower number means lag.
## Customize the panel
Select the sliders icon to choose which values and graph the panel shows. Drag the line below the panel to change its height. The launcher remembers your choice.
## Console
The filter shows only Info, Warnings or Errors. The search box shows only the lines with your text. Type a server command in the box at the bottom and press **Enter**.

# Settings
## Server Settings
Select **Save** to write the changes to `config.txt`, `user/overrosa.ini`, `overrosa/host.ini`, `overrosa/motd.txt` and `overrosa/icon.png`. **Revert changes** brings back the saved values. **Reset to defaults** sets the numbers back to their default values.
## Server Info
- **Server Name** is the name of the server.
- **Server Image** is a PNG of 256 KB or less that an OverRosa player sees. **Choose…** picks the file and **Remove** deletes it. It shows only with OverRosa compatibility on. The server reads `overrosa/icon.png` while it runs.
- **MOTD Message** is the message that players read when they join the server with the OverRosa client. It holds 250 characters at most and shows only with OverRosa compatibility on. The server reads `overrosa/motd.txt` while it runs.
- **Newspaper MOTD** is the text of the in-game newspaper (`readme.txt`).
- **Admin Password** is the password of the admin. In the game, type `/admin` and the password.
## Map
**Map** chooses the map of the mods or the map of the game. It lists the mods that bring map files. Save enables the chosen mod and moves the other map mods to `overrosa/disabled`; the map changes at the next start.
## OverRosa
**OverRosa compatibility** lets OverRosa clients load the mods of this server. It needs a restart, and the Plugins tab becomes **Plugins & Mods**.
With it on, the page shows these settings:
- **Show the Player List Publicly** shows the players to people who have not joined yet. It needs a restart.
- **Require All Mods** makes every mod required: no player can skip a mod. It needs a restart.
- **Allow Vanilla Clients** lets a client without OverRosa join, when no mod changes the map. When it is off, **If Not Allowed** chooses between **Refuse** and **Holding Game**.
- **Holding Game Text** is the chat message of the holding game. The game shows 63 characters in one line, so a longer text goes out as more lines. The default points to the OverRosa repository.
- **Refusal Text** is the sentence that a refused client reads.

Save writes the policy and the texts. They apply while the server runs.
## Requires restart
The launcher saves the setting. The server uses it after the next start.
## Launcher Settings
These settings apply at once. Choose the theme and the accent color here. 
## Past Logs
Each run of the server in Debug Mode saves its own log. This page lists them. Select a log to read or write its notes. **Pack the Selected Log** makes one zip to send.
## Advanced Settings
This page shows when **Debug Mode** is on. Use it to record more data about a run.

# Plugins
Plugins add features to the server. Mods change what the client shows. This page holds the plugins of the server and the Workshop. With OverRosa compatibility on, it also holds the mods of the server and its name becomes **Plugins & Mods**.
## Risk
- **low**: reads data or keeps its own files.
- **high**: changes the game.
- **highest**: runs inside the server with full access to it.
Turn on only plugins that you trust.
## The table
Select a column title to sort. Select it a third time, or right-click a title and select **My order**, to see your own order again. Right-click a title to choose the columns. Risk, Source, Author and Skippable are hidden at first. An icon before the name tells a plugin from a mod. A plugin shows On, Off, Error or Approval Needed. A mod shows On or Off. With OverRosa compatibility on, the list next to the search box shows **All**, **Plugins** or **Mods**.
## Mods
With OverRosa compatibility on, the table lists the mods of `overrosa/mods`. The **Skippable** column says if a player can join without the mod. A plugin has no mark there, so it sorts before the mods. The drawer of a mod has the tabs Summary, Info and Settings, like a plugin. The Info tab gives the author, the risk, and the reason of the answer: the map files, **Require All Mods**, a line of `overrosa/mods.ini`, or the `mod.ini` of the mod. The **Make Skippable** and **Make Unskippable** button of the Summary tab changes the line of `overrosa/mods.ini`. A map mod, or **Require All Mods** (Server Settings), fixes the answer.
The risk of a mod comes from its files. **Low** means that every file has a type that the game uses: map, 3D model, texture or sound. **High** means that the mod has a file of another type. **Dangerous** means a program, a script, a link, a file with no extension or a folder that the launcher cannot read. The author comes from the `author=` line of `mod.ini`. The source is **Local**, or **GitHub** when a `github=` line of `overrosa/mods.ini` names the mod.
The install button reads **Install Plugin/Mod…** and takes a `.svplugin` or a `.svmod`. You can also drop one of these files on the window. For a `.svmod`, a card shows the name, the author, the version, the file types and the permission **Replace Game Files** before anything is written. Select **Install** to unpack the mod into `overrosa/mods`. A package with the id of an installed mod replaces that mod: the card says so, the old folder is deleted, and the mod stays on or off as before. Stop the server first to replace a mod.
The switch of a mod moves its folder to `overrosa/disabled` and back, so the owner can keep a mod and turn it off. While the server runs, a change of a mod waits and the status shows **Restart Required**. It runs when the server stops. **Cancel the Change** removes it.
## Folders and order
Folders only arrange the list. A folder never turns a plugin or a mod on or off, never changes an approval and never changes `plugins\plugins.ini`, so the server runs the same plugins. A mod stays in its own folder under `overrosa/mods`.
- **New Folder…** asks for a name and for the plugins and mods that go in the folder. An item is in one folder at most.
- Select a folder row to open or close it. Space, Left and Right do the same with the keyboard.
- The switch of a folder turns every plugin and mod in it on, or off when all of them are on. A required plugin stays on. The switch is on when every item is on.
- Drag a plugin or a mod onto a folder to put it there. Drag it between two rows to change its place. Drag it among the rows without a folder, or below the last row, to take it out of its folder.
- Drag a folder to change the order of the folders.
- Right-click a folder to choose its items, rename it or delete it. A deleted folder leaves its plugins and mods installed, without a folder.
The launcher keeps the folders and your order in `plugin-folders.ini` next to `launcher.ini`. A `plugin=` line holds a plugin and a `mod=` line holds a mod. The server never reads that file. An update of the launcher keeps it, and a plugin or a mod with the same id stays in its folder when you choose another server folder.
## Right-click a plugin or a mod
The menu of a plugin turns it on or off, opens the approval review, moves it to a folder, copies the id and uninstalls it. The menu of a mod enables or disables it, moves it to a folder, copies the id and uninstalls it.
## Workshop
The Workshop tab lists the plugins of the SubVulpes Workshop. The launcher checks the signature of the list, and keeps a saved copy for when you are offline. Select **Refresh** to read it again. Select **Install** to install a plugin, or select a card to see its page and its pictures. An official plugin installs at once. A plugin of the community shows its review first. When the server runs, the install waits and runs at the next start that you make. **Update** shows when the catalog has a newer version. With OverRosa compatibility on, the tab lists mods too. A mod card has a **Mod** mark. **Install** downloads the mod and shows what it holds before it installs.
## Uninstall
**Uninstall…** deletes a plugin: its folder and its approval. The data that the plugin saved stays. Stop the server first. A required plugin, or a plugin that another plugin needs, stays.
## Install
Use **Install Plugin…** for a `.svplugin` file. The launcher shows what the plugin can do before it installs.
## Approval
A plugin needs your approval before it runs. **Review approval…** shows the review again. Stop the server first.
## Settings of a plugin
Select a plugin, open the **Settings** tab and select **Save**. A setting that says restart needed applies at the next start.

# Logs
## The console log
The console shows the lines of the run. Use the save icon in the console to copy it with the password removed.
## Past Logs
Each run saves its log in its own folder in `logs`. Open **Settings**, then **Past Logs**. Select a log, then read it, write a note, pack it into one zip to send it, or delete it. A deleted log cannot be restored. Debug Mode adds captures to the run, such as a crash dump.
## Crash reports
The server can save a dump when it crashes or freezes. Turn it on in **Advanced Settings**. Send the dump with the log.

# Problems
## The server does not start
Read the last lines in the console. Make sure that no other server uses the same port. Check that the folder has `data`.
## The server freezes
The launcher shows Frozen when no speed line comes for a long time. Use **Kill** and start again.
## The launcher cannot update
Check your internet connection. You can also install an update from a `.zip` file in **Launcher Settings**.

# Keyboard
- **F5** reads the plugins again.
- **Ctrl+L** clears the console.
- **Ctrl+F** goes to the console search.
- **Ctrl+S** saves the server settings.
- **Ctrl+Shift+D** turns Debug Mode on or off.
- **Tab** and **Shift+Tab** move between the controls. A dotted line shows the control that has the focus.
- **Space** or **Enter** presses a button, a tab or a list item. **Space** also turns a switch on or off, and turns the chosen plugin on or off in the plugin list.
- **Up** and **Down** change a drop-down. **Left** and **Right** change a choice between a few options.
