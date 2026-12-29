---
title: Privacy and permissions
section: system
order: 64
keywords: privacy, permissions, camera, microphone, screen, sandbox, security, passwords, kdbx
---
# Privacy and permissions

- **Permissions:** the first time an app wants the **camera**, **microphone**, **screen** or your
  files, the system asks you. In [Settings → Privacy](settings:privacy) you see and change each
  permission (Allow, Ask, Deny); the change applies immediately.
- **Indicators:** while something uses the camera, microphone or screen, a dot shows in the menu bar.
- **Isolated apps:** apps you install from the Store (`.lpk`) run in their own sandboxed process:
  they don't see your files except the ones you give them, and they can't run programs.
- **Signatures:** every installed app is verified with its signature before it opens.
- **Outside files:** PDFs, archives, images and videos are opened in separate, sandboxed processes.
- **Protected windows:** those showing passwords come out black in screenshots, recordings and
  remote desktop.

[Monitor](help:monitor) shows who each app connects to and which apps used the camera or microphone.

## Your passwords in a file of yours

Passwords keeps your vault in LordOS's own folder. If you want other password managers to open it, choose **Settings → File →
Convert…** in Passwords: it makes a standard `.kdbx` file in the folder you choose and compares every item. The vault from before
stays until you delete it. If another program or another computer changes the file, Passwords joins the changes, and asks you when
both sides changed the same item.
A double click on a `.kdbx` opens it in Passwords, or asks whether to add it to the list; that changes nothing
in the file. **Settings → Default Apps** chooses another program for them.
