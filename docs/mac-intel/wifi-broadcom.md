# Wi-Fi with a Broadcom card

**In development; not in any release yet (the latest is 0.8.10.5-beta). Not tried on a real Mac: we need people who try it.**

## Do I need it?

Only 47 models, from 2007 to 2015, and only if there is no Wi-Fi. In [the tables](../MAC-INTEL.md#every-model-by-year) they say **pkg** under Wi-Fi.
You don't have to work it out: LordOS looks at the model and at the card, and says nothing on a Mac that doesn't need it.

## How LordOS offers it

A few seconds after the desktop appears, from the USB stick too, a window asks **"Install this computer's Wi-Fi driver?"**

- **Install Driver** prepares it. It takes a few minutes; don't turn the Mac off. At the end choose your network in the menu bar. If LordOS asks you to restart, do it.
- **Not Now** changes nothing, and LordOS doesn't ask again. The driver stays in the **Store**, under **For this computer**.

Started from the ISO you don't need the Internet: the driver is on it. If the window says that it has to be downloaded, connect a cable or a phone by USB.

If you install LordOS on the disk after that, the driver goes with it.

**Only you can answer,** with this Mac's own keyboard or mouse. While somebody is connected from another computer, or the screen is shared, it can't be installed.

## Before you say yes

The driver is Broadcom's. Its code is closed and the last version is from 2015. It has two security flaws published in 2019
(CVE-2019-9501 and CVE-2019-9502), and we found no fix. Someone nearby could use them to freeze the computer or take control of it. Connect only to networks you trust. If a
cable is enough for you, you don't need this driver.

## Turning it off again

**Store → For this computer → Remove Driver**, and restart. The Wi-Fi stops working. What builds the driver stays on the disk, about 260 MB, because another
driver may need it; removing `linux-headers-amd64` in the Store takes most of it away.

## If it fails

The window says why, and what was undone. The Store's card then says what can be done: **Prepare Driver** tries again.

After an update of Linux the driver is prepared again by itself. If there is no Wi-Fi after one, look at that card first: it may tell you to restart, or which version to start.

## What to send us

**System Information → Report → Share on GitHub**, with this in **Anything else?** ([how it works](../MAC-SUPPORT.md#what-we-check-and-what-only-you-can-tell)):

- the model, such as `MacBookAir7,2`;
- what the window or the card said, word for word or in a photo;
- whether it worked: how far from the router, at 2.4 and at 5 GHz, and after sleep;
- the answers to these, in a Terminal:

  ```sh
  uname -r
  dkms status
  lspci -nn | grep -i network
  ```

Leave out your network's name and password. If it works, tell us as well.

How it is made: [PACKAGES.md, "Broadcom Wi-Fi on Macs"](../PACKAGES.md#broadcom-wi-fi-on-macs).
