## The short version

Files is LordOS's own file browser. It has tabs, four views (icons, list, columns and gallery), Quick Preview with the Space bar, the Trash, tags, search, archives you can open like folders, the computers and shared folders on your network, remote folders over SFTP, FTP and WebDAV, and your cloud accounts. Every change to the disk goes through `lord.fs`, which writes only in your home folder and your own disks.

[[shot:0]]

## Two panes side by side (since 0.8.10.3)

Press **F3**, or choose **View → Split View**, and the window shows two panes side by side. Each pane has its own folder, its own Back and Forward, its own view and its own selection. A strip above each pane names its folder, and the pane you are working in is underlined in the accent colour.

- **Tab** moves to the other pane and back. **Shift+Tab** takes you to the window's buttons and fields, and Tab then walks through them as usual. A click anywhere in the other pane does the same, and the item you clicked is selected, ready to drag.
- **Drag** files from one pane onto the other, or onto a folder inside it. As anywhere in Files, a drag moves and a drag with ⌥ copies. In development: onto another disk (a USB stick, a network folder, the cloud) a drag copies, and Shift moves.
- **F5** copies the selection into the other pane's folder and **F6** moves it there. Both are also in the Edit menu and in a file's right-click menu, next to **Open in Other Pane** for a folder. If a name is already taken, Files asks, as it always does.
- Each window keeps its own split.
- In a narrow window, such as a Workspaces tile, the panes go one above the other.
- In right-to-left languages the panes swap sides, and their text keeps to the right.
- Each theme's menu bar shows the new items. A theme that redraws Files with an app skin can toggle and switch the panes through the same actions.

Copies and moves between the panes use the same copy engine as a drag, so they come with its checks: a folder Files only browses says why it can't change, and the other pane must show a real folder. The Recents, the Trash, the Network page and the inside of an archive are not folders you can copy into.

[[shot:1]]

## How it stays safe

Files never runs a command. Copies, moves, renames and the Trash are `lord.fs` calls checked in `lord-server`, which refuses the folders the system reads to launch or install something. The split view adds no new permission: the second pane uses the same calls as the first.
