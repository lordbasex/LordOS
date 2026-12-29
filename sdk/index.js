// @lordos/sdk — everything a LordOS theme or app needs.
import { createElement, cloneElement, Fragment } from 'react';
import { render, onScreenChange } from '@lordos/runtime';
import { settings } from './settings.js';
import { createStore, useStore } from './store.js';
import { locale, tOptional, appName as appNameOf } from './i18n.js';
import { cleanThemeMeta, themeNamespace, themeText, themeNeedsNewer, themeModePatch, THEME_TEXT_MAX, communitySupports } from './thememeta.js';
import { lordosVersion as lordosVersionOf } from './system.js';

export { View, Text, Image, Terminal, Surface, MediaView, screen, addListener, useClock, system, layouts, getLayout, modifiers } from '@lordos/runtime';
export { displays as screenDisplays, mainDisplay, displayAt, displayFor, mainBox, holdKeyboard, shellHasKeyboard } from '@lordos/runtime';
export { onTextField, textFieldActive } from './textfocus.js';   // a text field of this process takes or leaves the focus
export { createStore, useStore } from './store.js';
export { cleanThemeMeta, themeOptions, themeOptionValue, themeOptionPatch, themeAuthor } from './thememeta.js';   // theme.json's sketch and options (0.8.9)
export { themeSupports, themeHides, SUPPORTS, UNIVERSAL_SETTINGS } from './thememeta.js';   // (0.8.9.6.3) theme.json "supports"
// (0.8.9.6.2) a community theme's own texts (theme-<id>) and the release it needs (minLordOS)
export { themeNamespace, themeText, themeLabel, lordosAtLeast, themeNeedsNewer, THEME_TEXT_MAX } from './thememeta.js';
export { settings, useSettings, useTrackedSettings } from './settings.js';
export { t, tOptional, tEnglish, useLocale, locale, languages, preferredLanguages, setPreferredLanguages, CORE_LANGUAGES, appName, formatDate, formatTime, formatNumber, weekdayName, monthName, setLanguage, reloadCatalogs, refreshRegion, direction, textDirection } from './i18n.js';
export { keyboard } from './keyboard.js';
export { regionOf, localeOf, regionCountry, languageOfLocale, regionOfLanguage, localeLanguage, regionLanguageCode, regionLabel, uiLanguageName } from './localename.js';   // glibc region names (installer, Settings)
export { LANGUAGE_NAMES } from './langnames.js';   // languages not translated yet (Settings → Language & Region)
export { useShortcuts, addShortcuts, runShortcut, shortcutList, shortcutsRev, shortcutTaken, shortcutInBase, addMenuBarKeys, comboLabel, comboWords, shortcutWords } from './shortcuts.js';
export { ContextMenu } from './contextmenu.jsx';
// spelling and ✨ AI on selected text (docs/SPELLING.md, docs/AI.md "Writing")
export { spellVersion, spellOn, spellLangs, spellInstalled, spellDefaults, spellRanges, useSpellRanges, spellSuggest, spellAddWord, spellRemoveWord, spellWordsList, spellIgnore } from './spell.js';
export { SPELL_PACKAGES, spellPackageOk, packageInstalled, toggleLang, spellLanguages, spellWords, badRanges } from './spellmodel.js';
export { useEditorSpell, EditorSquiggles, squiggleColorFor, spellHitAt, editorMenuRows } from './editorextras.jsx';
// Hands: an AI agent using the desktop through lordos-mcp (docs/HANDS.md)
export { handsStatus, handsStopped, setHandsOn, setHandsAllow, handsAllowSaved, handsMotionSaved, setHandsMotion, stopHands, answerHands, refreshHands,
  HANDS_LEVELS, HANDS_AGENTS, handsPersist, confirmHands, forgetHandsAndroid, androidLabel, cancelHandsConfirm, handsConfirmResult, resumeHandsGrant, handsLog, HandsPausedBox,
  handsAuditInfo, handsAuditPage, setHandsAudit, clearHandsAudit, handsAuditExported, handsAuditSentence } from './hands.jsx';
export { parseLogLine, filterLogRows } from './handslogmodel.js';
// Hands' audit trail as rows, filters and exports (Logs → "Alma - Hands"; docs/HANDS.md "The audit trail")
export * as handsAuditModel from './handsauditmodel.js';
import { HandsPrompt, HandsApprove, HandsConfirm, HandsBanner, HandsCursor } from './hands.jsx';
import { AlmaPanel } from './almapanel.jsx';
export { openAlmaPanel, closeAlmaPanel } from './almahands.js';
// Hands in an isolated system app's own process (runtime/app-host.js __lordHandsApp)
export { appAnswer as handsAppAnswer } from './handsappmodel.js';
export { handsEvent } from './handsevent.js';
export { isNews as handsNews, forget as handsForget } from './handseventmodel.js';
export { makeRefs as handsMakeRefs, editorValue as handsEditorValue, editorText as handsEditorText, grantChange as handsGrantChange, grantPaused as handsGrantPaused, pausedNotice as handsPausedNotice, peerOf as handsPeerOf } from './handsmodel.js';
export { textFocusBox } from './components.jsx';
export { WritingPanel, writingReady, writingOn, writingChoice, setWritingOn, writingMenuFor, writingRun } from './writing.jsx';
export { writingEnabled, TRANSLATE_LANGS } from './writingmodel.js';
export { liveSpeech } from './livespeech.jsx';
export { speak, stopSpeaking, pauseSpeaking, replaySpeaking, closePlayer, saveSpeech, speaking, player, speakSelection, speakAvailable, registerSelection, speechMenu, speechItems, useMenusWithSpeech, voiceSettings, VOICE_DEFAULTS, previewVoice, tryVoice } from './voice.js';
export { VOICE_LANGS, VOICES, voiceLabel, voicePackage, modelPackage, hasVoice, PREVIEWS_PACKAGE } from './voicecatalog.js';
export { parseWav, levelDb, quietEnough, roomCheck, takeName, trimSilence, joinPhrases, phraseDone } from './voicerecmodel.js';
export { scanVoices, installVoices, removeVoices, packagesFor, voiceConf, setVoiceConf, addOwnVoice, removeOwnVoice, ownVoiceName } from './voicemanager.js';
export { dictation, dictationAvailable, dictationModels, startDictation, stopDictation, cancelDictation } from './dictation.js';   // speaking instead of typing (lord-stt; docs/VOICE.md "Dictation")
export { dictateLang, dictateView, dictateClock, insertDictation, dictateErrorKey, DICTATE_MAX_SECONDS } from './dictatemodel.js';
// Sentinela, the process guard (docs/SENTINELA.md): its models, its rules and its session service
export { LLM_MODELS, ENGINE_PACKAGE, llmModel, llmHandsModel, packagesForModel, llmPackageOk } from './llmcatalog.js';
export { TRIGGERS, ACTIONS, SENTINELA_DEFAULTS, factLines, presentAlert, INVESTIGATE_ACTIONS, RISKS } from './sentinelamodel.js';
export { VM_ACTIONS, vmWhy, vmFactLines } from './sentinelavm.js';
export {
  sentinelaAlerts, sentinelaEngine, sentinelaPrefs, setSentinelaPrefs, refreshSentinelaEngine, runSentinelaAction, sentinelaOnBattery,
  clearSentinelaAlerts, actionLabel as sentinelaActionLabel, installLlm, removeLlm, almaReady, investigateProcess, translateWithAlma,
  sentinelaBlocked, refreshBlocked, blockProgram, unblockProgram, runInvestigateAction, setBrainBackend, setBrainThreads,
} from './sentinela.js';
export { describeProgram, describeApp, saveAlmaTranslation, translationKey } from './describe.js';
export { ShieldGlyph } from './sentinelaglyph.js';
import { resetShortcuts } from './shortcuts.js';
import { startAppShortcuts } from './appshortcuts.js';
export { useAppShortcuts, checkAppShortcut, appShortcutShadowed, addAppShortcut, removeAppShortcut, setAppShortcutKeys, setAppShortcutFocus } from './appshortcuts.js';
export { pickable as appShortcutPickable, resolveBinding as appShortcutApp, APP_SHORTCUTS_MAX } from './appshortcutsmodel.js';
export { AppSwitcher, openSwitcher, cycleAppWindows, switcherKeys, switcherGrabs, switcherHold } from './appswitcher.jsx';
export { switcherPrefs, SWITCHER_DEFAULTS, validColor } from './switchermodel.js';
export { RemoteDeskApp } from './remotedesk.jsx';
export { osk, oskState, startOsk } from './osk.js';
export { OskPanel, OskIcon, OskStatus, oskLift } from './osk.jsx';
export { trackpad, useTrackpads, hasTouchpad, registerGestureActions, lastSwipe, TRACKPAD_DEFAULTS, trackpadConfig, setTrackpad } from './trackpad.js';
export { ime, useIme } from './ime.js';
export { wayland, x11SelfScale, setX11Scaling } from './wayland.js';
export { loginItems, loginFirst } from './loginonce.js';
export { useLauncherApps, launchApp, refreshApps, guestLauncherApps, isLinuxApp, linuxAppFor, shortAppName, windowAppName, windowPixelIcons, LetterIcon, iconFromFile, webAppIcon, webProfileIcon, APP_CATEGORIES, appCategory, appSearch, appSearchFields, appMatchesQuery } from './apps.js';
export { isTerminalProgram, launcherGrid, TERMINAL_EMULATOR_IDS } from './launchergridmodel.js';
export { APP_GROUPS, launcherGroup, groupApps, startView, groupRows, groupKey, keepSelection } from './appgroupsmodel.js';   // Classic's start menu by category
// Web apps (docs/WEBAPPS.md): the registry through lord.webapps, profiles, the probe, the permission questions
export { webApps, useWebApps, refreshWebApps, webAppsAvailable, webAppEntry, webRunning, launchWebApp, probeWebApp, installWebApp, webAppCall, webAppOfWindow, webAppMemory, webEngine,
  webBadges, siteIcons, wantSiteIcon, refreshSiteIcon, siteIconBusy, siteIconStatus, webDeveloper, setWebDeveloperMode, webSearchEngine, setWebSearchEngine,
  restartWebApp, quitWebApp, restartWebEngine } from './webapps.js';
export * as notifyTones from './notifytones.js';
export * as webAppsModel from './webappsmodel.js';
export * as flathubModel from './flathubmodel.js';
export * as flathub from './flathub.js';           // Flathub's jobs and state (the Store, Settings → Flatpak)
// Android apps (LordOS-bridge docs/ANDROID.md §3.1, §3.2): the rules, the session's state and the native-format icon
export * as androidModel from './androidmodel.js';
export { launcherSections } from './androidmodel.js';
export { androidState, setAndroidSource, refreshAndroid, relaunchAndroidApp, androidInstall, androidLaunch, androidTurnOn, LOADING_APP as ANDROID_LOADING_APP } from './android.js';
export * as androidStore from './androidstore.js';       // the Store's Android apps over lord.android.store (apps/store/androidpages.js)
export { AndroidAppIcon, AndroidBadge, AndroidPlate, androidIcon, androidIconState, ANDROID_GREEN } from './androidicon.js';
// the folders a Flatpak app may change (docs/FLATPAK.md, "Folders an app may change"): asked by Files, listed in Settings
export { openWithFlatpak, grantFolder, allowFolderFor, flatpakRunning, FlatpakFolderSheets } from './flatpakfolders.jsx';
export * as flatpakFoldersModel from './flatpakfoldersmodel.js';
export { canShareWithAndroid, AndroidShareSheet } from './androidsharepick.jsx';
export { shareWith as shareWithAndroid, shareTargets as androidShareTargets } from './androidshare.js';
export * as androidShareModel from './androidsharemodel.js';
import { startAndroidReceived } from './androidreceived.js';
export { compareNames, nameParts, compareParts, nameSortKey } from './collate.js';
import { windowIcon as windowIconOf } from './apps.js';
import { ImeOverlay } from './ime.js';
import { startOsk } from './osk.js';
import { startGtkMenus } from './gtkmenus.js';
import { startWindowMemory } from './windowmemory.js';
import { OskPanel, OskStatus } from './osk.jsx';
import { registerStatusItem } from './statusitems.js';
import { ClipboardPanel, ClipboardToast, clipboard as clipboardApi } from './clipboard.js';
import { SpotlightPanel } from './spotlight.js';
import { RemoteBadge } from './remote.js';
import { SharePrompt, sweepShareGrants } from './share.js';
import { CaptureCorner } from './capturestatus.jsx';
import { linuxIds } from './apps.js';
export { share, shareHolder, shareRev } from './share.js';
export { fileshare } from './fileshare.js';
export * as FS from './filesharemodel.js';
export { remote, remoteViewers, sshLogin, remoteCidr, remoteMinutesLeft, remoteAccess, remoteVideo, remoteIceServer, remoteFingerprint } from './remote.js';
export { inhibitShortcuts } from './kbinhibit.js';
export { shortcutsWho } from './kbinhibitmodel.js';
export { perms, permsRev, requestPermission, markDeviceUse, useIndicators, PermissionPrompt, registerPrivacySection, privacySections, PERMISSIONS, onPermissionRevoked, micStart, micStop, micLevel, shortcutsWhoText } from './privacy.js';
// the capture indicator by the clock (screen, camera, microphone): themes draw it as <PrivacyIndicators />
export { PrivacyIndicators, CaptureGlyph, useCaptureRows, setBarInView, useBarInView, useCapturePanelOpen } from './capturestatus.jsx';
export { useEdgeReveal, holdBars, useBarHold, useBarsHeld } from './barreveal.js';   // a bar or Dock that hides and comes back at its edge
export { FullscreenEdge } from './fullscreenedge.jsx';   // (0.8.10) a bar that gives way to a full-screen desktop
export { StudioPanel, StudioWindow, StudioSettings, MicModePanel, studioAvailable, openStudioApp, openStudioSettings } from './studio.jsx';
export { captureRows, captureGlyph, captureSummary, rowStops } from './capturemodel.js';
import { PermissionPrompt } from './privacy.js';
import { Powerbox } from './powerbox.jsx';
import { MailPickPrompt } from './mailpick.jsx';
export { openFile, saveFile, Powerbox } from './powerbox.jsx';
// documents and printing (M9): PDF, archives, fonts, print dialog and emoji
export { docAvailable, DocImage, releaseImage, releaseBlob, saveBlob, fontInfo, fontSample, fontGrid, decodeImage, convertImage, makeTextPdf, makeImagePdf, pdfThumb, warmDocs } from './doc.js';
export { pdf } from './pdf.js';
export { archive } from './archive.js';
export { print, queueName } from './print.js';
import { startPrintForget } from './print.js';
export { emoji, Grid as EmojiGrid, ToneBar as EmojiToneBar } from './emoji.jsx';
import { PrintDialog } from './printdialog.jsx';
import { tellUnsaved } from './savenotes.js';
import { RestorePrompt, startSessionRestore, markThemeSwitch, unmarkThemeSwitch, logOut, themeFellBack } from './sessionrestore.jsx';
import { ThemeSwitchOverlay, showThemeSwitch, hideThemeSwitch, notifyThemeNotApplied, noticeMovedTheme } from './themeswitch.jsx';
import { askPower, canPower } from './power.jsx';
export { PowerDialog, powerAsk, POWER_SECONDS } from './power.jsx';
import { EmojiPanel } from './emoji.jsx';
export { admin } from './admin.js';
export { videoPrefs, setVideoPrefs, videoHardware, videoError, videoOptimizing, VIDEO_MODES, VIDEO_DEFAULTS } from './video.js';   // docs/VIDEO.md
import { startVideo } from './video.js';
export { browserFrameResult, browserFrameNotes, browserFrameState, browserTabsInTitlebar, setBrowserTabsInTitlebar } from './browserframe.js';   // docs/WAYLAND.md
import { startBrowserFrame } from './browserframe.js';
import { startFirewallNotice } from './firewallnotice.js';
import { startNetStatus } from './netstatus.jsx';
import { startCleanerStatus } from './cleanerstatus.jsx';
import { startClipboardStatus } from './clipstatus.jsx';
import { startBackupStatus } from './backupstatus.jsx';
import { startAndroidSys, holdAndroidSettings } from './androidsys.js';
import { startAndroidCam } from './androidcam.js';
import { startAndroidWatch } from './androidwatch.js';
import { startAndroidStore } from './androidstore.js';
import { registerAndroidStatus } from './androidstatus.jsx';
import { startCloud } from './cloudstatus.jsx';
export { errorText, statusText, codeError, parseCode } from './errors.js';
export { logs } from './logs.js';
export { parseLordLog, sortFiles, fileGroup, fileLabel, isPrevious, isOlder, levelMatch, LEVEL_MAX, cloudAccounts, inRange, rowText, exportLine, SOURCE_GROUPS, toggleGroup } from './logfile.js';
export { LordOSLogo, LordOSGlyph, LordOSWordmark } from './logo.js';
export { Alma, almaSource } from './mascot.js';
export { Alma as Lumo, almaSource as lumoSource } from './mascot.js';   // keep:lumo — the names until 0.8.9.6.3, for themes written then
export { DesktopWidgets, registerWidgetType, setWidgets, desktopWidgets } from './widgets.js';
export { BATTERY_DEFAULTS, batteryPrefs, batteryStep } from './batterypolicy.js';
export { useDevices, deviceList, deviceName, deviceShort, deviceValue, deviceVia } from './devices.js';
export { devicesFrom, fractionOf as deviceFraction, toneOf as deviceTone, kindOf as deviceKind } from './devicesmodel.js';
// (0.8.9.5) the apps used on each display: a theme's quick launch and its suggestion of the usual apps (sdk/displayapps.js)
export { startDisplayApps, useQuickApps, useDisplaySuggestion, quietDisplayApps, forgetDisplayApps, setDisplayAppsOn, displayAppsOn, displayAppsStored, openDisplayApps } from './displayapps.js';
export { registerWidgetKind, widgetKinds, widgetCatalog, addDeskWidget, removeDeskWidget, setDeskWidget, resizeDeskWidget, startDeskWidgets, deskWidgetSize, kindSizes, WidgetDropTarget, widgetDrag, deskWidgetsShown, widgetDisplayKey } from './deskwidgets.jsx';
export { Markdown, markdownHeadings, parseMarkdown, parseInline, toggleTask } from './markdown.jsx';
export {
  dock, useDockEntries, dockActivate, dockMenu, appWindowItems, registerDockMenu, registerDockActions, registerDockActivate, dockQuickActions, launcherIdOf, dockIdOf, dockIdOfWindow,
  launchDockItem, dockPrefs, DOCK_DEFAULTS, dockHideSettings, DOCK_HIDE_MODES, DOCK_SIZE_MIN, DOCK_SIZE_MAX, DOCK_MAGNIFY_MAX, dockBadgeMetrics, useDockCovered, quitApp, DOCK_LAUNCHER, useTrash, trashState, refreshTrash, openTrash, emptyTrash, trashMenu, countTrash,
  dockDrag, dockPoof, beginDockDrag, registerDockTarget, dockDragJustEnded,
} from './dock.js';
export { cleanWindowLabel, WINDOW_LABEL_MAX } from './windowlistmodel.js';
export { minimizedSection, loginAppItems, withoutLoginApp } from './dockmodel.js';   // (GitHub #314) minimized windows in the Dock's own section; (#500) Settings → Session's Open at Login list
export { trashMenuItems, trashInfoLine } from './trashmenumodel.js';     // the Trash's quick menu (#303): Files' sidebar and the Dock's
// Chromium-family browsers' profiles (sdk/browserprofilemodel.js): read from their Local State as untrusted data
export { browserProfiles, refreshBrowserProfiles, windowProfile, noteLaunchedProfile, forgetLaunchedProfile, launchedProfiles } from './browserprofiles.js';
export { BROWSERS as PROFILE_BROWSERS, isProfileBrowser, profileChoice, cleanProfileChoices, cleanDisplayProfiles } from './browserprofilemodel.js';
export { sound, useSound, useSoundPeak, useMicLevel, soundState, defaultSink, defaultSource, microphones, headsetMics } from './sound.js';
export { nearbyDevices, lowEnergySide, btErrorKey } from './btlistmodel.js';   // Settings → Bluetooth's nearby list (issue #78)
export { NO_SELECTION, clickSelect, keepShown } from './listmodel.js';   // a list's pointer selection (Shift range, Ctrl toggle), e.g. Backups' restore browser (#231)
export { setCardMode } from './soundcards.js';         // (#332) a sound card's output mode, and a card found on "pro-audio" or "off"
export { modeChoices, modeLabel, hasModes, stuckProfile, isModeCard } from './soundcardmodel.js';
export { isBluetoothCard } from './btaudiomodel.js';
export { SoundOutputList, useSoundOutputs } from './soundoutputs.js';   // choosing the output by the volume (issue #58)
export { monitor, useMonitor, followSamples, monitorSamples, monitorProcesses, monitorConnections, monitorDevices, monitorDetail, MONITOR_HISTORY, diskTempHistory, DISK_TEMP_HISTORY, firewall, firewallState } from './monitor.js';
export * as fwRule from './fwrule.js';            // checks what the user types for a firewall rule
export * as netModel from './netmodel.js';        // (0.8.5) Monitor → Network: search tokens, filters, the tree
export { packages, packageList, refreshPackages, packageFile, loadWasm } from './packages.js';
import { refreshPackages, forgetGonePackaged, packageList as packageListOf } from './packages.js';
export {
  windows, wm, openedAt, useWindows, configureWindows, getApp, listApps, isLiveSystem, appIdOf, workArea, workAreaOf, maxAreaOf, barStripOf, hiddenBarIds, useHiddenBars, fullscreenBarIds, useFullscreenBars, transientDesktops, desktopStrip, homeDesktop, fullscreenDesktopsOn, canFullScreen, pointerWorkArea, appMenus, useAppMenus, windowTitle, windowMenuTitle, windowAccent, appRegistry, appMenuClick,
  registerBuiltinApp, isSystemApp, snapPreview, snapRect, snapZoneAt, isWindowLocked, moveGrab, SNAP_DWELL_MS, locksChanged, snapEnabled, SNAP_ZONES, useWindowHidden, windowsOutOfSight, useWindowsOutOfSight, activeDesktop, desktopList, desktopNames, renameDesktop, moveDesktop,
  keepWindowsInWorkAreas, pointerDisplay, windowChrome, windowFrameKey, desktopFocus, setDesktopFocus, onBeforeThemeSwitch,
} from './windows.js';
// Desktops and the Overview (docs/DESKTOPS.md)
export { desktopName, switchDesktop, nextDesktopBy, addDesktopAndShow, closeActiveDesktop, removeDesktopById, moveToDesktopItems, flowDesktopKeys, classicDesktopKeys, flowGrabs, ctrlArrowsOn, desktopSwipe, DesktopHud } from './desktops.js';
import { startDesktops, desktopsForThemeSwitch, desktopAt, indexOfDesktop } from './desktops.js';
import { themeStackForSwitch, themeMinimizedForSwitch, startThemeStack, reapplyThemeStack } from './themestack.js';
// the brief level indicator of the volume, brightness and keyboard-light keys (docs/SHORTCUTS.md)
export { LevelHud, showLevel } from './levelhud.js';
export { overview, OverviewBackdrop, OverviewChrome, openOverview, closeOverview, toggleOverview, toggleAppWindows, overviewOpen, setDesktopDecor } from './overview.jsx';
export { codeStatus } from './codesig.js';
import { reportRefusedCode } from './codesig.js';
export { WindowShell, WINDOW_EDGE, useWindowButtons, titleBarPx, themeTitleBar, SeamCover, windowButtonName } from './windowshell.jsx';
export { MaximizeHover, MaximizeMenu, maximizeMenu, openMaximizeMenu, closeMaximizeMenu } from './maximizemenu.jsx';
export { csdLightsPlace, CSD_LIGHT, CSD_GAP, CSD_INSET, CSD_BAR } from './csdlights.js';   // a style's lights over a libadwaita window's (0.8.10)
export { maximizeMenuModel, maximizeMenuEntries, maximizeMenuStep, maximizeMenuPlace, canOpenByHover } from './maximizemenumodel.js';
export { WINDOW_BUTTON_SIDES, windowButtonsPref, WINDOW_BUTTON_SCREEN_SIDES, windowButtonsFor, windowButtonsShown, windowButtonsSidePatch, WINDOW_BUTTON_SIZES, windowButtonSizePref, buttonSizeScale, scaledBar, titleBarDefault, titleBarRange, titleBarHeight, titleBarHeightPref, titleBarHeightPatch, titleFontSize, fitInBar, maximizeMenuOn, SMALL_BAR, BAR_MIN, windowMenuTiling } from './windowbuttons.js';   // title bar buttons' side (issue #58), size (#151, #219), the Window menu's layouts (#151)
export { DRAG_MODIFIERS, dragModifierPref } from './moddragmodel.js';   // ❖ or Alt + drag anywhere in a window (#219)
import { startModDrag } from './moddrag.js';
import { startStylePack } from './appskins.jsx';
export { term } from './terminal.js';
export { clipboard, clipboardHistory, clipboardPanel, openClipboardPanel, clipboardKind, toast } from './clipboard.js';
export { restoreMode, setRestoreMode, restoreBrowsers, setRestoreBrowsers } from './sessionrestore.jsx';
export { spotlight, spotlightOpen, calc as spotlightCalc, convert as spotlightConvert } from './spotlight.js';
export { registerSpotlightSource, searchEverything, clearSearchHistory, setSearchHistory } from './spotlight.js';
// (Hands) an app only the person opens (sdk/handsdeny.js): official themes mark its launcher tile final
export { appDenied as appPersonOnly, appPersonOnlyWhy, agentInputBelowFull, refuseAgentInput, capturePatch } from './handsdeny.js';
// session notifications, menu bar status items, Clock (alarms) and Help (docs/SYSTEM.md)
export { notify, dismissNotification, updateNotification, openNotification, useNotifications, notifications, notifyHistory, clearNotifyHistory, NotificationBanner, setBannerPlacement } from './notify.js';
export { registerStatusItem, StatusItems, statusItems, shownStatusIds, setStatusPanelPlacer, statusPanelAt, statusPanelRoom } from './statusitems.js';
export { MoonGlyph, SunGlyph, ContrastGlyph, LayersGlyph, BluetoothGlyph, SignalGlyph } from './quickglyphs.jsx';   // quick settings' glyphs (issue #114)
export { setBacklight, useBacklight } from './hwkeys.js';   // the Control Center's brightness slider (issue #114)
export { MENUBAR_DEFAULTS, menuBarPrefs, menuBarPatch, netItemPatch, netItemHidden, netItemSideBySide, cleanerItemShown, outputChoices, monthCells, monthWeeks, weekStartFor, wifiBars, wifiTile, wifiTileView, backlightOf, backlightValue } from './menubarmodel.js';   // what the bar shows (issue #58)
export { menuBarEveryDisplay, barDisplays, hasBar, hiddenBars, maximizedOn, withBarStrip, BAR_HIDE_MODES, barHideMode, barHidePatch, BAR_DWELL_MS, BAR_PULL_PX, edgeDwells, edgePulled, displayIdFor, activeBarId, pinBar, focusDisplayId, panelLeft, inBar, insideDisplay, BAR_PROTECTED, statusItemShown, savedBarOrder, barItemKey, barOrder, barOrderMove, barOrderReset, BAR_TEXT_TONES, barLookPrefs, barLookPatch, fadeColor, barSurface, barStrip } from './menubarmodel.js';   // a bar on every display, hidden over a maximized window
export { SUB_DELAY, SUB_GRACE, selectable, stepIndex, edgeIndex, menuAction, typeAhead, matchIndex, subPlace, aiming, barIndex, barHover, MENU_MAX_W, menuWidth, holdsPersonRow, rowDeny, rowFinal, SUBMENU_MARK_STYLE } from './menunav.js';   // menus from the keyboard
export { sharedTicker, idleStore } from './ticker.js';
export { companion, statusItem, companionEvent, statusItemEvent } from './companion.js';
export { clockAlarms, clockTimer, timerStart, timerPause, timerResume, timerReset, timerLeft, stopwatch, swStart, swStop, swLap, swReset, swElapsed, nextAlarm, nextFire } from './alarms.js';
export { help } from './help.js';
import { NotificationBanner } from './notify.js';
import { startAlarms } from './alarms.js';
import { startDiskWatch } from './diskwatch.js';
import { startFileshareNotice } from './fileshare.js';
import { startSoundCards } from './soundcards.js';
import { startSentinela } from './sentinela.js';
import { maybeStartTour } from './help.js';
import { FirstStart, startFirstStart } from './firststart.jsx';
import { liveStartWindow } from './livestart.js';
import { getApp as getAppOf, isLiveSystem as isLiveSystemOf, wm as wmOf, windows as windowsStore, unsavedWorkOf, unsavedWorkIds, runBeforeThemeSwitch } from './windows.js';
import { planSwitch, encodeCarry, decodeCarry, unsavedApps } from './themecarrymodel.js';
export const windowIcon = (w) => windowIconOf(w, getAppOf);
export { systemInfo, systemReport, lordosVersion, useSystemInfo, selfAccount, useSelfAccount, useServerStats, useCpuUsage, memUsedKB, formatBytes, formatDuration } from './system.js';
export * as fs from './fs.js';
export { useDirectory } from './fs.js';
export { ThemeProvider, useTheme, DEFAULT_TOKENS, solidOver, AppAppearance, themeStyleTokens } from './theme.js';
// (0.8.10.3, GitHub #481) the optional Style colours: a custom accent, the active window's border, the widgets' colour
export { STYLE_COLOR_SUPPORTS, validHex, parseHex, inkOn, customAccentOf, styleTokens, accentPresetPatch, accentCustomPatch, pickerColors,
  pickerMove, PICKER_COLUMNS, FOCUS_BORDER_WIDTHS, focusBorderPrefs, focusBorderPatch, focusBorderWidth, WIDGET_COLORS, WIDGET_COLOR_NAMES,
  widgetColorChoice, widgetTint, widgetSurface, widgetColorMenu } from './stylecolorsmodel.js';
export { ColorGridPicker } from './colorgrid.jsx';
export { APPEARANCES, appearanceOf, appearanceTokens } from './appearancemodel.js';
export {
  Button, Toggle, RowLabelContext, Spinner, usePending, afterPaint, useAppFocused, Segmented, SidebarItem, SectionTitle, ScrollView, TextInput, TextArea, FormFields, hasTextFocus, takeTextFocus, keepTextFocus, releaseTextFocus, textFocusOwner, Stepper, Slider,
  AppHost, useAppWindow, useUnsavedWork, useUnsavedClose, useKeyboard, focusToken, restoreFocus, pasteIntoFocused, FloatingWindows, useWindowState, useFilesDrop, FilesDropHint,
} from './components.jsx';
// A form's password field whose text never exists in JavaScript when it can be typed natively (docs/TEXT-INPUT-SECRET.md)
export { PasswordField, usePassword, samePasswords, refreshPasswordKind } from './passwordfield.jsx';
export { dropKept } from './secretfield.jsx';      // a kept password released (lord.secret.keepDrop)
export { useLoginSecret } from './loginsecret.js';   // a sign-in form's password, needed more than once (kept in lord-server)
export { sortDrop, dropCount } from './filedrop.js';
// Keyboard focus (sdk/focus.js): a highlighted item that skips separators, for lists that open from a focusable control
export { menuStep } from './focusmodel.js';
export { agentRefused, handsKeyNode, keyFocused } from './focus.js';
export { slowClick, DOUBLE_CLICK_MS, SLOW_CLICK_MAX_MS, SLOW_CLICK_SLOP } from './slowclick.js';   // the slow second click that renames in place (Files)
// Files' clipboard, copy/move jobs and free names, shared with the desktop's icons (sdk/fileops.js)
export { fsVersion, bump as bumpFiles, fileClipboard, copyFiles, cutFiles, canPaste as canPasteFiles, freeName, jobState as fileJobState, jobsWaiting as fileJobsWaiting,
  jobErrors as fileJobErrors, jobBarOf as fileJobBar, cancelJob as cancelFileJob, onFileMoved, transfer as transferFiles, transferAsking as transferFilesAsking, pastePlan, paste as pasteFiles, jobsNow as fileJobsNow, moveExact as moveFileExact } from './fileops.js';
export { pasteFrom, offerable, pasteAsk } from './clipfiles.js';
export { freeNameOf, nameBytes, NAME_MAX, renameSelection } from './filenames.js';
export { conflictChoices, planTransfer } from './fileconflicts.js';
export { createJobQueue } from './jobqueue.js';
// the icons on the desktop (files of the Desktop folder, places, app launchers): one component for every theme
// (sdk/deskicons.jsx, its API for theme authors is at the top), the runtime (sdk/deskicons.js) and the model
// (sdk/deskiconsmodel.js)
export { DesktopIcons, desktopIconsMenuItems, deskDropTarget, dropOnDesktop, deskIconDrag, deskSelection, deskIconsShown } from './deskicons.jsx';
export { DesktopPlaceIcon } from './placeicons.jsx';
export { diskIconOf } from './diskicon.js';
export { deskTheme, deskIconsPrefs, useDeskIconsPrefs, setDeskIconsPrefs, deskFolder, useDeskFolder, resolveDeskFolder, addToDesktop, removeFromDesktop, launcherIdOfApp } from './deskicons.js';
export { ICON_SIZES as DESK_ICON_SIZES, SIZE_ORDER as DESK_ICON_SIZE_ORDER, SORT_KEYS as DESK_ICON_SORT_KEYS, PLACES as DESK_ICON_PLACES, MAX_LAUNCHERS as DESK_MAX_LAUNCHERS } from './deskiconsmodel.js';
import { FloatingWindows } from './components.jsx';
// One stacking order for the desktop: <Layer name>, <Overlay anchor> (docs/LAYERS.md)
export { LAYERS, Layer, Overlay, WindowSheet, Portal, useWindowSheetArea, shellLayers } from './layers.js';
export { useNavigateButtons, useVisitHistory, navFor, visitNote, visitStep } from './navbuttons.js';   // a mouse's back and forward buttons (#234)
// where a small floating bar goes and comes back (the reading-aloud player's rule; Screenshots' toolbar uses it too)
export { placePlayer as placeFloatingBar, rememberPlace as rememberFloatingBar } from './voiceplayermodel.js';
import { Layer, enableShellLayers } from './layers.js';
export {
  ToolbarButton, ToolbarGroup, Toolbar, ToolbarSpacer, ToolbarDivider, Hairline, MenuButton, SearchField, EmptyState, GroupBox, FormRow, spacing, typeScale, controlSize, ConfirmDialog, ChoiceDialog,
  Dropdown, Checkbox, RadioGroup, Tabs, Popover, Tooltip, ProgressBar, Disclosure, DisclosureGlyph, SearchGlyph,
} from './controls.jsx';
// an app's settings in a window of their own: Machines', the Voice Recorder's
// the microphone or camera an app uses (0.8.10.6), chosen the same way in each app's settings
export { MicCard, MicLine, CameraCard, LevelMeter } from './sourcepicker.jsx';
export { micChoice, micToUse, micInUse, micLabel, cameraChoice, legacyCamera, camerasOf } from './sourcemodel.js';
export { SettingsWindow, SettingsHead, SettingsCard, SettingsRow, PillButton, useWindowPalette } from './settingswindow.jsx';
export { AskLess, LessWas, lessTitle, lessText } from './askless.jsx';
export { useMoreBelow, MoreBelow } from './morebelow.jsx';
export { useSecurityKey, useKeyEntry, SecurityKey, KeyTouch, KeyPinKept, pinKeptText } from './securitykey.jsx';
export * as securityKeyModel from './securitykeymodel.js';
export { SettingsChoice, RecoveryReason, RecoveryDates, RecoveryKeyView } from './recoverykey.jsx';
export { settingsKit, glyphHex } from './settingskit.jsx';      // a machine's settings' look: glyphs, side rows, pills, sheets
// the language lists' search (0.8.10): the login screen, the installer, Settings → Add language…
export { LanguagePicker, LANG_SEARCH_H, LANG_PAD } from './langpicker.jsx';
export { matchRank, filterLanguages, secondName } from './langpickermodel.js';
export { CommandBlock } from './codeblock.jsx';   // a command shown as code, with Copy (Settings → AI → Hands)
// (0.8.8.8) lists whose rows are chosen with the pointer and the keys: Shift ranges, Ctrl toggles, type-to-find
export { List, Table, TABLE_HEAD, tableWindow } from './lists.jsx';
export { media, useMedia, usePlayer, nowPlaying, useNowPlaying, linuxPlayers, useLinuxPlayers, NowPlayingTile, mediaFormatTime, thumbFor, useThumb, userDirs, openMarkup } from './media.js';
export { useCameras, refreshCameras } from './cameras.js';   // the camera list, made on a worker, again on hotplug
export * as imageEdit from './imageeditmodel.js';   // the image editor's math (crop presets, resize, redaction; issue #30)
export { upscaleModels, upscaleSize, enhanceImage, UPSCALE_MODELS, UPSCALE_PACKAGES, enhancedName, imageMenu } from './upscale.js';   // Real-ESRGAN (lord-upscale; docs/AI.md "Image")
export { disks, useDisks, needsDiskFormats, openDiskFormats } from './disks.js';
export { unmountedDisks, diskRelease, partMountable, partUnmountable } from './diskplaces.js';
// safes (docs/ENCRYPTED-DISKS.md): in no release yet; without lord.safe, safesAvailable() is false and nothing shows
export { safes, safesAvailable, safeRefusesAgent, watchKeys, useSafes, useKnownSafes, forgetSafe, forgetSafes, safeMoved, safesListed, useSafeRows, useSafeSpace, askSafe, openSafeSettings, settingsShows, safeMoves, safeChangeable, safesGrow, safeCan, oweRecovery } from './safe.js';
export * as safeParts from './safeparts.jsx';                  // the fields and requests a safe's sheets and its settings share
export * as safeSettingsModel from './safesettingsmodel.js';
export { SafeMeter, SafeSideMeter, spaceText, spaceWarning, fileSizeText } from './safespace.jsx';
export { SafeSheets, SafePrompt, safeMenu } from './safesheets.jsx';
export { SafeGlyph, SafeIcon, LockGlyph } from './fileglyphs.jsx';
import { SafePrompt } from './safesheets.jsx';
import { startSafes } from './safe.js';
import { namesSafe } from './insafe.js';
import { settingsText } from './settings.js';
export { namesSafe, safeGate } from './insafe.js';
export * as safeModel from './safemodel.js';
export { lan } from './lan.js';                                  // Files → Network (docs/FILES.md)
export { smart, smartSummaries, useSmartSummaries, diskTempLimit, diskAlertPrefs, setDiskAlerts } from './smart.js';
export { parseSmartctl, prettyAttrName, ATTR_KEYS, HEALTH_RANK } from './smartparse.js';
export { backup, useBackup, backupStatus } from './backup.js';   // Backups (docs/SYSTEM.md)
export { backupItemState, backupMenu } from './backupstatusmodel.js';   // Backups' item in the bar (backupstatus.jsx)
export { cloud, useCloud, cloudState } from './cloud.js';        // Cloud (docs/CLOUD.md)
export * as cloudModel from './cloudmodel.js';
export { CloudGlyph, StatusGlyph, StatusBadge, UsageRing, AccountBadge, SpaceBar, UnkeptOffer, unkeptText, freeUp, KeptWith, keptWithText } from './cloudui.jsx';
export { cleaner } from './cleaner.js';   // Cleaner (docs/CLEANER-ARCHITECTURE.md)
export { statusWord } from './cleanerstatus.jsx';
export { androidSys, refreshAndroidSys, androidSupported, androidOfferNow, ensureAndroid, androidInfo, androidTurnOnSize, turnOnAndroid, removeAndroid, stopAndroid, setAndroidMic, setAndroidGamepads, setAndroidGamepadSwap, androidGamepadsPresent, setAndroidVolume, androidAdbReady, setAndroidAdb, holdAndroidAwake, androidPrefs, setAndroidPrefs, ANDROID_PACKAGE, restartAndroid, androidNetRow, androidGpuPlan, setAndroidGpu, retryAndroidGpu } from './androidsys.js';
export { androidCamera, refreshAndroidCamera, setAndroidCamera, chooseAndroidCamera } from './androidcam.js';
export { cameraNote as androidCameraNote, cameraChoices as androidCameraChoices } from './androidcammodel.js';
export { gpuInUse, gpuNote, gpuRestartNeeded } from './androidgpumodel.js';
export { microgAvailable, setMicrog, microgLeftoversNow } from './microg.js';
export { IDLE_CHOICES as ANDROID_IDLE_CHOICES, androidVersionLabel, volumeNote as androidVolumeNote, volumeRestartNeeded as androidVolumeRestart } from './androidsysmodel.js';
export { cleanerPalette, CLEANER_THEMES } from './cleanertheme.js';
export { oldKernels, kernelPlanOk } from './oldkernels.js';
export { lordosUpdate, availableUpgrades, restartNeeded, updatePrefs, setUpdatePrefs, UPDATE_DEFAULTS } from './updates.js';   // updating LordOS in place (docs/UPDATES.md)
// Store → Discover, "Suggested for your computer": packages for the detected hardware (docs/PACKAGES.md)
export { suggestions, refreshSuggestions, reevaluate as reevaluateSuggestions, dismissSuggestion, markSuggestionsSeen, unseenSuggestions } from './suggestions.js';
export { vaultAvailable, vaultRequest, vaultRequestSecret, onVaultEvent, keyring, autofill, autofillReveal, KeyringPrompt, AutofillButton, askKeyringUnlock, passwordsState, saveLogin, SaveLoginOffer, openVaults, useWatched, VaultTag, VaultPick, FillNotes, useSaving, SaveNotes, noticeColor } from './vault.js';   // Passwords and keyring (docs/PASSWORDS.md)
export { loginHosts, shareHosts, typedSecret, loginEntry } from './loginmodel.js';   // sign-in forms and Passwords: exact hosts, typed or filled
import { KeyringPrompt } from './vault.js';
// Mail, Calendar, Contacts and Reminders through the sandboxed helper lord-maild (docs/MAIL.md)
// Databases: MySQL and MariaDB through the sandboxed helper lord-sql (docs/DATABASES.md)
export { sqlAvailable, sqlRequest, sqlOpen, onSqlEvent, sqlFavorites, sqlPasswords } from './sql.js';
export { guideFor, cleanAppPassword, stripsSpaces } from './mailguidemodel.js';   // Mail's app-password steps per provider
export { isOauthAccount, microsoftAccount, oauthErrorKey, SIGNIN_TIMEOUT_MS, MICROSOFT_SERVERS } from './mailoauthmodel.js';   // Mail's Microsoft sign-in
export { mailAvailable, mailSecretOk, mailRequest, onMailEvent, setMailTap, mailConfig, mailAccounts, mailStatus, autoconfig, accountNames, accountColor, OAUTH_PROVIDERS, DAV_PRESETS, davPreset, davAccountBase, linkedMailAccounts, openDavSetup, openMailAccounts, trackMailStatus, isolatedPim, pickFileFd, closeFileFd, mailCloudAccounts, mailCloudLink, mailLocalSearch } from './mail.js';
export { profilesOf as mailProfiles, activeProfile as activeMailProfile, scopeAccounts as mailScopeAccounts, addProfile as addMailProfile,
  updateProfile as updateMailProfile, removeProfile as removeMailProfile, switchProfile as switchMailProfile, notifyAllowed as mailNotifyAllowed, MAX_PROFILES as MAX_MAIL_PROFILES } from './mailprofilesmodel.js';
export { focusModeOf as mailFocusModeOf, focusActive as mailFocusActive, setFocusMode as setMailFocusMode, cleanFocusMode as cleanMailFocusMode } from './mailfocusmodel.js';
export { accountInitials } from './mailnamemodel.js';
export { davServices, calSelection, calendarRows, hasNewCalendars, pickPatch, paneServiceRows } from './mailservicesmodel.js';   // #241: what an account syncs
export { calendars, events as calendarEvents, reminders, usePim, usePimQuery, pimRev, startOfDay, pimCache, usePimLocked } from './calendar.js';
export { saveErrorKey as pimSaveErrorKey } from './pimlockmodel.js';   // QA RC2-03: the keyring locked
export { FilePicker } from './filepicker.jsx';
import { PortalFilePrompt } from './filepicker.jsx';
import { ScreenCastPrompt, ShotOverlay } from './screencast.jsx';
import { VoicePlayer, VoiceSavePrompt } from './voiceplayer.jsx';
import { LiveSpeechPanel } from './livespeech.jsx';
export { openVaultFile, isVaultFile } from './vaultopen.js';
export { several as severalVaults, calledOf as vaultCalled, openingOf as vaultOpening, itemKey as vaultItemKey } from './vaultfill.js';   // several vaults open: a sign-in's items (docs/PASSWORDS-VAULTS.md 6)
export { openFileWithApps, openUrl, revealPath, openFolder, openCalendarApp, openGuidePage } from './sysopen.js';   // opening files/apps for the isolated system apps
export { books as addressBooks, contacts, displayName as contactName, initials as contactInitials, ContactPhoto } from './contacts.js';
import { startMail } from './mail.js';
import { startReminders } from './calendar.js';
// Settings' hardware pages (docs/SETTINGS.md): displays, Night Light, battery, Bluetooth, idle, clock
export {
  displays, useDisplays, applyDisplay, keepDisplay, revertDisplay, arrangeDisplay, setDisplayMirror, setMainDisplay, setDisplayOn, loginScreenScale, setLoginScreenScale, selfIsAdmin, setCaptureAllDisplays, setAutoRotateDisplays, displayConfirm, DisplayGlyph, nightPrefs, NIGHT_DEFAULTS, nightWindow,
  nightActive, nightAmount, setNightManual, previewNight, nightTick, sunTimes, battery, useBattery, BatteryGlyph, powerPrefs, POWER_DEFAULTS,
  powerProfiles, usePowerProfiles, onPowerProfileResult, bluetooth, useBluetooth, onBluetoothResult, setBluetoothPower, timedate, useTimedate, menuClock, clockPrefs,
  CLOCK_DEFAULTS, applyIdle,
} from './hardware.jsx';
import { startAutoMode } from './automode.js';
import { WindowMenuFallback, KeyMoveOverlay } from './windowmenuui.jsx';
import { MaximizeMenu } from './maximizemenu.jsx';
import { DisplayConfirm, BluetoothPrompt, PolkitPrompt, PortalOpenPrompt, WebAppAskPrompt, WebAppInspectPrompt, WebAppRestartPrompt, WebAppMenu, startHardware } from './hardware.jsx';
import { GlobalShortcutsPrompt } from './globalshortcuts.jsx';
export { KeyComboField, useGlobalShortcuts, checkGlobalShortcut, setGlobalShortcut, forgetGlobalShortcuts } from './globalshortcuts.jsx';
import { startTray } from './trayitems.jsx';
export { useTrayItems } from './trayitems.jsx';
export { trayNames } from './traymodel.js';
// Settings → Displays: numbering, Identify (a big number on each real display) and magnetic arrangement
export { identifyDisplays, identifying as identifyingDisplays, IDENTIFY_MS } from './displaysui.jsx';
import { DisplayIdentify } from './displaysui.jsx';
export { displayNumbers, snapDisplay, resolveDrop, placementOk as displayPlacementOk, SNAP_PREVIEW_PX, scaleChoices, scaleTiles, loginScaleState, displayCanTurnOff } from './displaylayout.js';
// Fans and cooling (lord-fand, docs/FANS.md): Settings → Cooling and Monitor → Cooling
export { useFan, fanStatus, fanHistory, fanCase, fanControl, refreshFan, coolingVariant, heatColor, CoolingArt, GpuArt, FanCurveChart, formatTemp, FAN_HISTORY } from './cooling.jsx';
export { DEFAULT_CATEGORIES, defaultFor, defaultInfo, setDefaultFor, resetDefaultFor, candidatesFor, defaultOpenerId, nativeOf } from './defaults.js';
export { registerBundle, bundleFor } from './openwith.js';   // folders shown as one item (Machines' .lordvm)
export { registerOpenProvider, registerOpenProviders, openProvidersFor, openHintsFor, suggestedProviderFor, defaultProviderFor, setDefaultProvider, openExtOf } from './openwith.js';   // "Open with" providers (machines; later LordBridge, Wine)
// deactivated built-in apps (Store → Installed; docs/PACKAGES.md, "Deactivating LordOS apps")
export { appsOff, isAppOff, useAppsOff } from './appsoff.js';
export { DEACTIVATABLE, CORE_APPS, canDeactivate, isCoreApp, openersAvailable } from './appsoffmodel.js';
export { deactivateApp, activateApp, offerActivate } from './appsoffactions.js';
// optional LordOS apps (Machines, Databases): their programs are packages of their own (docs/PACKAGES.md, "Optional LordOS apps")
export { appInstalled, whenAppInstalled, refreshOptionalApps, installableApps, offerInstall, openStorePage, optionalPresence } from './optionalapps.js';
export { optionalOf } from './optionalappsmodel.js';
import { startAppsOff } from './appsoffactions.js';
// apps mode's guest side: inside a Machines guest, this desktop's windows go to the host one by one (guestwin.js)
export { guestAppsMode } from './guestwin.js';
// what runs in Machines and what is in apps mode, as lord-server says it: no lord.vm call while nothing runs (vmlibrary.js;
// docs/VIRTUALIZATION.md "The shell and the machines")
export { vmState, vmAnyActive, vmLibraryChanged } from './vmlibrary.js';
export { guestLauncherItems, cleanGuestApps, sameGuestApps, launchAskStep, isGuestAppId, keptGuestItems, shownGuestItems } from './guestappsmodel.js';
import { startGuestWin } from './guestwin.js';
export { notifyPrefs, appNotifyPrefs, setAppNotifyPrefs, setNotifyApps, dndActive, NOTIFY_DEFAULTS } from './notify.js';

// ---- installed themes ----

export const themes = {
  list: () => lord.themes.list().map((t) => {
    let meta = {};
    try { meta = t.meta ? JSON.parse(t.meta) : {}; } catch (e) { /* invalid theme.json */ }
    // translated name and description: LordOS's own (shell.theme.<id>.*), then (0.8.9.6.2) the theme's own namespace
    // (theme-<id>.theme.name/description, a community theme's locales), then theme.json; a theme's texts go through
    // themeText (one line, no control or bidi-override characters, a fixed length)
    // (0.8.9) sketch, options and desktopArrows: what Settings shows for a theme it doesn't know by id (sdk/thememeta.js)
    const ns = themeNamespace(t.id);
    const own = (k, max) => themeText((ns && tOptional(`${ns}.theme.${k}`)) || meta[k], max);
    return { id: t.id, current: t.current, hidden: !!meta.hidden, name: tOptional(`shell.theme.${t.id}.name`) || own('name', THEME_TEXT_MAX.name) || t.id,
      description: tOptional(`shell.theme.${t.id}.description`) || own('description', THEME_TEXT_MAX.description), ...cleanThemeMeta(meta, t.id),
      // it couldn't start in this session (lord-server went back to the one before): Settings → Appearance says why
      failed: t.failed === true, failedWhy: typeof t.failedWhy === 'string' ? t.failedWhy : '', failedCode: t.failedCode === true,
      // (0.8.9.6.2) installed from a file by the person (docs/THEMES-GUIDE.md "Community themes"): a community theme
      // whatever its theme.json says, confirmed or not, and the capabilities it declared
      ...(t.user === true ? { user: true, community: true, supports: communitySupports(cleanThemeMeta(meta, t.id).supports), trusted: t.trusted === true, caps: Array.isArray(t.caps) ? t.caps.map(String) : [],
        author: cleanThemeMeta(meta).author || (typeof t.installedAuthor === 'string' ? t.installedAuthor.slice(0, 80) : ''),
        // (0.8.9.6.3) where it came from (a file or the verified styles catalog), its archive's SHA-256, the version
        // installed, and whether LordOS withdrew it (the catalog's revoked list: lord-server won't start it)
        source: t.source === 'catalog' ? 'catalog' : 'file', zipSha256: /^[0-9a-f]{64}$/.test(t.zipSha256 || '') ? t.zipSha256 : '',
        installedVersion: typeof t.installedVersion === 'string' ? t.installedVersion.slice(0, 40) : '', revoked: t.revoked === true } : null) };
  }).filter((t) => !t.hidden),         // the login screen (themes/greeter) can't be chosen
  // (0.8.9.6.2) Install from a file: lord-themec checks and builds the .zip in its sandbox, lord-server installs what it
  // built into the person's themes folder. Resolves with { ok, id, error, why, report } (report: the checks' findings).
  install(path) {
    const job = typeof lord.themes.install === 'function' ? lord.themes.install(String(path)) : 0;
    if (!job) return Promise.resolve({ ok: false, error: 'start', report: null });
    return new Promise((resolve) => {
      const poll = () => {
        let r = null;
        try { r = lord.themes.installJob(job); } catch (e) { r = { done: true, ok: false, error: 'start' }; }
        if (!r || r.done) resolve(r || { ok: false, error: 'start' });
        else setTimeout(poll, 150);
      };
      setTimeout(poll, 100);
    });
  },
  // (0.8.9.6.3) Install or Update a community style from the verified desktop styles catalog (docs/design/THEMES-CATALOG.md):
  // only the id goes to lord-server, which takes the archive's address, size and SHA-256 from the catalog it checked,
  // downloads it and then does exactly what install(path) does. Resolves like install, with error "network", "hash",
  // "revoked", "newer", "unknown", "mismatch" or "busy" too; onPhase('download' | 'build') while it runs.
  installFromCatalog(id, onPhase) {
    const job = typeof lord.themes.installFromCatalog === 'function' ? lord.themes.installFromCatalog(String(id)) : 0;
    if (!job) return Promise.resolve({ ok: false, error: 'busy', report: null });
    return new Promise((resolve) => {
      const poll = () => {
        let r = null;
        try { r = lord.themes.installJob(job); } catch (e) { r = { done: true, ok: false, error: 'start' }; }
        if (!r || r.done) resolve(r || { ok: false, error: 'start' });
        else { if (onPhase && r.phase) onPhase(r.phase); setTimeout(poll, 200); }
      };
      setTimeout(poll, 100);
    });
  },
  // (0.8.9.6.3) the verified catalog: { catalog (the cleaned copy, or null), busy, error, checked, sequence }
  catalog: () => { try { return lord.themes.catalog ? lord.themes.catalog() : null; } catch (e) { return null; } },
  // a check of the catalog: when Appearance's catalog part opens (at most every 6 hours), and forced by Refresh
  catalogRefresh: (force = false) => { try { return !!lord.themes.catalogRefresh?.(!!force); } catch (e) { return false; } },
  // a style's screenshot ('dark' | 'light') once it is here and checked against the catalog, else null (fetched now)
  catalogShot: (id, which) => { try { return lord.themes.catalogShot?.(String(id), which === 'light' ? 'light' : 'dark') || null; } catch (e) { return null; } },
  // the person confirmed "This theme isn't from LordOS…" (only Settings asks; a theme's code can't: js_theme.c)
  trust: (id) => !!lord.themes.trust?.(id),
  // a community theme the watchdog took off may be tried again, or removed
  retry: (id) => !!lord.themes.retry?.(id),
  remove: (id) => !!lord.themes.remove?.(id),
  current: () => lord.themes.list().find((t) => t.current)?.id || null,
  // the current theme's entry (null on the login screen or without lord.themes)
  info: () => { try { return themes.list().find((t) => t.current) || null; } catch (e) { return null; } },
  // Switches theme live, in the same session: lord-server checks the new theme's code first (the verified-code
  // check), then discards this JS context and loads the new one behind a short "Changing the desktop style" overlay
  // (themeswitch.jsx). The LordOS app windows that are open come back in the new theme (themeReopen, read once by
  // startShell); Linux app windows, isolated apps' included (their own processes), stay connected and simply get the
  // new theme's frame. A window's unsaved work (wm.setUnsavedWork; QA Round 12 TL-1) is carried across when its app can
  // (the Text Editor's tabs come back with their text, still unsaved); while a window holds work that can't be carried
  // it isn't switched (false, nothing changed, no notification: Settings asks first with themes.unsavedWork() and
  // passes { discard: true } once the person chose Switch anyway). false also when it can't be switched to (refused
  // or failed before): nothing changed, and a notification says so.
  use(id, opts = {}) {
    const before = settings.get();
    const listed = new Set(carryFailed.map((u) => u.id));   // asked about after the last attempt couldn't write them
    carryFailed = [];
    runBeforeThemeSwitch();               // stores that save a moment after the last change (Notes) write now
    // every LordOS app window, asked about its unsaved work before anything changes (sdk/themecarrymodel.js)
    let plan = { carry: {}, unsaved: [], keep: new Set() };
    let open = [];
    try {
      open = windowsStore.get().filter((w) => { const a = getAppOf(w.id); return a && !a.builtin; });
      plan = planSwitch(open, unsavedWorkOf);
    } catch (e) {
      // the windows couldn't be asked: never a silent loss; the last 8 come back as before, and only Switch anyway goes on
      console.error('theme switch: the windows could not be asked about unsaved work:', e?.message || e);
      if (!opts.discard) return false;
      plan = { carry: {}, unsaved: [], keep: new Set(open.slice(-8).map((w) => w.id)) };
    }
    if (plan.unsaved.length && !opts.discard) return false;
    let reopen = [];
    try {
      reopen = open.filter((w) => plan.keep.has(w.id))
        .map((w) => ({ app: w.app, id: w.id, args: w.args && !namesSafe(w.args) ? JSON.parse(JSON.stringify(w.args)) : null, minimized: !!w.minimized,
          frame: { x: w.x, y: w.y, w: w.w, h: w.h }, maximized: !!w.maximized, desk: indexOfDesktop(w.desktop) }));
    } catch (e) { reopen = []; }
    let entry = null;
    try { entry = themes.list().find((x) => x.id === id) || null; } catch (e) { entry = null; }
    // (0.8.9.6.2) a theme whose theme.json asks for a newer LordOS (minLordOS) isn't loaded: nothing changes, and a
    // notification says which release it needs (Settings shows the same instead of Apply)
    let release = '';
    try { release = lordosVersionOf().version; } catch (e) { release = ''; }
    const needs = themeNeedsNewer(entry, release);
    if (needs) { notifyThemeNotApplied({ ...entry, needsLordOS: needs }); return false; }
    markThemeSwitch();
    // (0.8.9.6.3) the mode follows the theme: the one it had there before, else the theme's own (Luna: light)
    let modes = {};
    try { modes = themeModePatch(before, themes.current() || before.theme || 'default', entry || { id }); } catch (e) { modes = {}; }
    // (QA Round 9 TS-1) the windows' order too: the window the person was using keeps the front and the keyboard
    let stack = null;
    try { stack = themeStackForSwitch(); } catch (e) { stack = null; }
    // (QA 0.8.10.2 RC1-06) the minimized windows that stay connected (Linux, Android, isolated apps: Mail's) stay minimized
    let mins = null;
    try { mins = themeMinimizedForSwitch(); } catch (e) { mins = null; }
    // the carried states kept before lord-server is asked: one that can't be is unsaved work like any other
    const carried = encodeCarry(plan.carry);
    if (carried && !writeCarry(carried)) {
      const lost = open.filter((w) => { try { return w.id in plan.carry && !!unsavedWorkOf(w.id)?.dirty?.(); } catch (e) { return true; } });
      // Switch anyway discards only what the dialog listed: a window whose state failed to be written just now wasn't
      if (lost.length && (!opts.discard || lost.some((w) => !listed.has(w.id)))) { carryFailed = lost.map((w) => ({ id: w.id, app: w.app })); unmarkThemeSwitch(); return false; }
    }
    // (QA Round 14 N-9R) the mode or accent the new theme brings reaches Android from the new context, once it answers
    // its Wayland clients: sent now, Android's apps relaunch into a compositor that reads nothing for the whole load
    holdAndroidSettings(true);
    let switched = false;
    try {
      settings.set({ theme: id, themeReopen: reopen.length ? reopen : null, themeDesktops: desktopsForThemeSwitch(), themeStack: stack && stack.length ? stack : null,
        themeMinimized: mins && mins.length ? mins : null, ...modes });
      lord.settings.save(settingsText());
      showThemeSwitch(entry?.name || id);
      switched = !!lord.themes.use(id);
    } catch (e) { holdAndroidSettings(false); throw e; }   // never left held by a throw (a false answer: released below)
    if (switched) return true;
    // not switched (lord-server answered before touching anything): the session goes on in this style
    if (carried) writeCarry('');
    hideThemeSwitch();
    settings.set({ theme: before.theme ?? null, themeReopen: before.themeReopen ?? null, themeDesktops: before.themeDesktops ?? null, themeStack: before.themeStack ?? null,
      themeMinimized: before.themeMinimized ?? null, mode: before.mode, themeModes: before.themeModes ?? {} });
    unmarkThemeSwitch();
    holdAndroidSettings(false);
    lord.settings.save(settingsText());
    try { entry = themes.list().find((x) => x.id === id) || entry; } catch (e) { /* keep the one read before */ }
    notifyThemeNotApplied(entry || { id });
    return false;
  },
  // The LordOS app windows whose unsaved work a switch now would lose (it can't be carried): [{ id, app, name, count }],
  // one entry per app, for Settings' "Switch anyway?" dialog. Empty: themes.use(id) switches with nothing lost.
  unsavedWork() {
    runBeforeThemeSwitch();
    let plan = { unsaved: [] };
    try { plan = planSwitch(windowsStore.get().filter((w) => { const a = getAppOf(w.id); return a && !a.builtin; }), unsavedWorkOf); } catch (e) { return []; }
    // the last switch couldn't write what those windows carry (a full disk, too large): they count as unsaved until it can
    const open = new Set(windowsStore.get().map((w) => w.id));
    const failed = carryFailed.filter((u) => open.has(u.id) && !plan.unsaved.some((x) => x.id === u.id));
    return unsavedApps([...plan.unsaved, ...failed]).map((u) => ({ ...u, name: appNameOf(getAppOf(u.app)) || u.app }));
  },
};

// ---- unsaved work carried across a theme switch (sdk/themecarrymodel.js) ----
// Kept in lord-server's memory (lord.themes.keepCarry), which outlives this JavaScript context, and never on the disk: it has the
// text of files, those of a safe among them (docs/ENCRYPTED-DISKS.md section 7). Emptied ('') when the switch didn't happen, and
// CARRY_KEEP_MS after the new context started, not when it read it: a new style that fails in its first seconds sends
// lord-server back to the old one, whose startShell reads the same text again. A watchdog fallback after that (a community
// style that stalls) and Ctrl+Alt+Shift+Backspace don't go through themes.use and carry nothing. true when it is kept.
function writeCarry(text) {
  try { return lord.themes.keepCarry(text) === true; } catch (e) { console.error('theme switch: the unsaved work could not be kept:', e?.message || e); return false; }
}
let carriedIn = new Map();
let carryFailed = [];       // [{ id, app }]: windows whose carried state the last themes.use couldn't write
function readCarry() {
  let text = '';
  try { text = lord.themes.carried() || ''; } catch (e) { text = ''; }
  carriedIn = decodeCarry(text);
  // what no window took by then (its app turned off or removed) is dropped, and lord-server's copy emptied
  if (text) setTimeout(() => { carriedIn = new Map(); writeCarry(''); }, CARRY_KEEP_MS);
}
const CARRY_KEEP_MS = 15000;
// What this window carried from the theme before (its app's carry()), once: the second call gives null.
export function takeCarried(id) {
  if (!carriedIn.has(id)) return null;
  const s = carriedIn.get(id);
  carriedIn.delete(id);
  return s;
}

// (QA Round 15, TL-1 check) A change of language or region remounts the whole interface (LocaleRoot below): every
// window's React state goes, and the Text Editor came back with one empty "Untitled", its unsaved text lost with no
// "Save changes?" at the close. Just before that remount the windows are asked for their carried states as a theme
// switch asks them (wm.setUnsavedWork carry), and each gets its own back once with takeCarried(id) as it mounts again.
// In memory only (the same JS context goes on); what no window took within REMOUNT_KEEP_MS is dropped, so a window
// opened later with the same id never gets an old state. Stores that save a moment after the last change write now.
const REMOUNT_KEEP_MS = 5000;
export function carryAcrossRemount() {
  runBeforeThemeSwitch();
  const kept = [];
  for (const id of unsavedWorkIds()) {
    const hooks = unsavedWorkOf(id);
    if (!hooks || typeof hooks.carry !== 'function') continue;
    let s = null;
    // a copy: the state must not change with the old tree's objects while it waits
    try { const c = hooks.carry(); s = c == null ? null : JSON.parse(JSON.stringify(c)); } catch (e) { console.error(`carry across the language change (${id}):`, e?.message || e); s = null; }
    if (!s || typeof s !== 'object') continue;
    carriedIn.set(id, s);
    kept.push([id, s]);
  }
  if (kept.length) setTimeout(() => { for (const [id, s] of kept) if (carriedIn.get(id) === s) carriedIn.delete(id); }, REMOUNT_KEEP_MS);
}
let localeKeyShown = null;   // the language and region LocaleRoot last drew with

// Session: log out, lock the screen or go back to the login screen so another
// user can sign in without closing this one (docs/SESSIONS.md). Locking and switching user need
// lord-sessiond (managed()); in a session viewed only from the browser, locking closes the
// browser's access.
export const session = {
  quit: logOut,
  managed: () => typeof lord.session !== 'undefined' && lord.session.managed(),
  lock: () => typeof lord.session !== 'undefined' && lord.session.lock(),
  switchUser: () => typeof lord.session !== 'undefined' && lord.session.switchUser(),
  // Restart… and Shut Down… (0.8.1): a confirmation with a 60 s countdown (sdk/power.jsx), then
  // lord-sessiond decides. canPower(): only in a session lord-sessiond shows on the monitor.
  canPower,
  restart: (opts) => askPower('reboot', opts),
  shutdown: (opts) => askPower('poweroff', opts),
};

// The screen size changed: everything is redrawn with the new measurements.
const screenRev = createStore(0);
onScreenChange(() => screenRev.set((v) => v + 1));

// Entry point of a theme: respects the theme chosen by the user.
export function startShell(element) {
  startDesktops();
  const wanted = settings.get().theme;
  const current = themes.current();
  if (wanted && current && wanted !== current) {
    // lord-server loaded this theme in place of the one chosen (a community theme taken off by the watchdog, or
    // Ctrl+Alt+Shift+Backspace, main.c community_back): this one is the choice now; asking for the other again would
    // undo the rescue a moment later (QA ws174: back to Classic after 5 s)
    const fellBack = themeFellBack();
    if (!fellBack && lord.themes.use(wanted)) return;
    // the chosen theme didn't start (it threw, or was refused at login) and lord-server kept this one: the choice
    // goes back to the theme that runs, and the person is told why the style didn't change
    let entry = null;
    try { entry = themes.list().find((x) => x.id === wanted) || null; } catch (e) { entry = null; }
    if (fellBack || entry?.failed) settings.set({ theme: current });
    if (entry?.failed) notifyThemeNotApplied(entry);
  }
  try { lord.input?.pointerAccent?.(null); } catch (e) { /* older server */ }   // LordOS's black arrow; a theme may tint it (setPointerAccent)
  startStylePack();                     // the theme's pointer colours, sounds and font, or LordOS's own (appskins.jsx)
  refreshPackages();                    // after the theme's configureWindows
  startAppsOff();                       // deactivated apps open nothing; their background work stays off (appsoffactions.js)
  startGuestWin();                      // inside a Machines guest only: apps mode's endpoint (guestwin.js)
  enableShellLayers();                  // menus, popovers and prompts go to their layer (sdk/layers.js)
  resetShortcuts();                     // the dispatcher exists only in the session (sdk/shortcuts.js)
  startAppShortcuts();                  // (#310) the person's own shortcuts that open an app, asked last (sdk/appshortcuts.js)
  startModDrag();                       // ❖ (or Alt) + drag anywhere in a window moves or resizes it (moddrag.js, #219)
  reopenAfterThemeSwitch();
  render(createElement(LocaleRoot, null, element));
  // live ISO: the installation assistant opens by itself, in front, or System Information for the
  // boot entry "Check this computer" (livestart.js)
  if (isLiveSystemOf()) {
    const opening = liveStartWindow(lord.system.info(), getAppOf);
    if (opening) setTimeout(() => wmOf.open(...opening), 300);
  }
  startAlarms();                        // Clock alarms and timer, with the app closed
  startMail();                          // new-mail notifications and passwords on demand (docs/MAIL.md)
  startReminders();                     // calendar and reminder alarms, with the apps closed
  startAndroidReceived();               // files Android apps shared with LordOS: "Show in Files" (androidreceived.js)
  startPrintForget();                  // what was printed and is still to be taken out of the printing system (printforget.js)
  startSafes();                         // safes: what is open, and the list Passwords shows (safe.js; nothing without lord.safe)
  // (0.8.9) a new account's first session: choose the desktop (firststart.jsx); "Welcome to LordOS" waits for it
  if (!startFirstStart({ list: themes.list, current: themes.current, use: (id) => themes.use(id), onDone: maybeStartTour })) maybeStartTour();
  startHardware();                      // Night Light, idle timers, battery in the menu bar (hardware.jsx)
  startAutoMode();                      // (0.8.9.6.3) Appearance → Mode → Automatic: dark from sunset to sunrise (automode.js)
  startTray();                          // the tray icons of Linux apps next to the status items (trayitems.jsx)
  startFirewallNotice();                // once per session: saved firewall rules that aren't in force (firewallnotice.js, #636)
  startFileshareNotice();               // folder sharing paused on another network (fileshare.js, docs/FOLDER-SHARING.md)
  startDiskWatch();                     // notices when a disk gets too hot or its health gets worse
  startSoundCards();                    // (#332) a sound card found on "pro-audio" or "off", a default output with nothing connected
  startSentinela();                     // the process guard, once the person turns it on (docs/SENTINELA.md)
  startVideo();                         // browser video without hardware decoding (video.js, docs/VIDEO.md)
  startBrowserFrame();                  // "Browsers: tabs in the title bar" left for Chromium to quit (browserframe.js)
  setTimeout(sweepUninstalledGrants, 5000); // a screen-share grant doesn't outlive its app (share.js)
  startCleanerStatus();                 // Cleaner's still item by the clock; its panel reads only while open
  startClipboardStatus();               // (#288) the clipboard history's icon, off until turned on (clipstatus.jsx)
  startBackupStatus();                  // (0.8.10) Backups' item, off until turned on (backupstatus.jsx)
  startAndroidWatch();                  // the launcher's list follows Android's entries while it runs (androidwatch.js)
  startAndroidSys(registerAndroidStatus); // Android's lifecycle and its item while it runs (androidsys.js, androidstatus.jsx)
  startAndroidCam();                    // the computer's camera for Android apps, off until turned on (androidcam.js)
  startAndroidStore();                  // the Store's Android apps over lord.android.store, when it is there (androidstore.js)
  startCloud();                         // Cloud's item by the clock (with an account) and its notifications (cloudstatus.jsx)
  startNetStatus();                     // (0.8.5) the menu bar's network item and the blocklists' daily update
  startOsk();                           // the on-screen keyboard (osk.js, docs/ON-SCREEN-KEYBOARD.md)
  startGtkMenus();                      // (0.8.10) GTK apps' menus in Flow's bar while settings.gtkAppMenus is on (gtkmenus.js)
  registerStatusItem('osk', OskStatus, 6);
  watchPackaged();                      // an app dpkg installed or removed shows without a new session
  startWindowMemory();                  // each app reopens where it was (windowmemory.js, docs/WINDOWS.md)
  startSessionRestore();                // the apps that were open come back (sessionrestore.jsx, docs/SESSIONS.md)
  setTimeout(tellUnsaved, 1200);        // files a slow disk didn't get before the last log out (savenotes.js)
  setTimeout(reportRefusedCode, 800);   // "This LordOS component was modified and was not loaded" (docs/SIGNING.md)
  setTimeout(noticeMovedTheme, 1500);   // (0.8.9.6.3) "Celeste is now a community style…", once (themesmovedmodel.js)
}

// A screen-share grant doesn't outlive its app, even one removed with dpkg behind the shell's back.
function sweepUninstalledGrants() {
  try { sweepShareGrants(new Set(packageListOf.get().map((p) => p.id)), linuxIds()); } catch (e) { /* next session */ }
  try { forgetGonePackaged(); } catch (e) { /* next session */ }
}

// A packaged app comes and goes with dpkg, behind the shell's back: one stat every few seconds, and only a change reads the list.
function watchPackaged() {
  if (typeof lord === 'undefined' || typeof lord.apps?.packagedStamp !== 'function') return;
  let last = lord.apps.packagedStamp();
  setInterval(() => {
    const now = lord.apps.packagedStamp();
    if (now === last) return;
    last = now;
    refreshPackages();
    sweepUninstalledGrants();
  }, 5000);
}

// After Settings → Appearance switched theme: the windows that were open replace the ones the new
// theme opens by itself at start.
function reopenAfterThemeSwitch() {
  const list = settings.get().themeReopen;
  // read (and emptied) whatever happens: a file left by a switch that never opened its windows holds no one's work now
  readCarry();
  if (!Array.isArray(list) || !list.length) {
    carriedIn = new Map();
    // only Linux or Android windows were open: their order alone (QA Round 9 TS-1)
    startThemeStack();
    return;
  }
  settings.set({ themeReopen: null });
  for (const w of windowsStore.get()) if (!getAppOf(w.id)?.builtin) wmOf.close(w.id, true);
  for (const r of list) {
    if (!r || typeof r.app !== 'string' || !getAppOf(r.app)) continue;
    const inst = typeof r.id === 'string' && r.id.includes('#') ? r.id.split('#')[1] : null;
    const id = wmOf.open(r.app, { ...(inst ? { instance: inst } : null), ...(r.args ? { args: r.args } : null), frame: r.frame, desktop: desktopAt(r.desk) });
    if (id && r.maximized) wmOf.toggleMaximize(id);
    if (id && r.minimized) wmOf.minimize(id);
  }
  // (QA Round 9 TS-1) the order from before the switch, LordOS, Linux and Android windows together; the windows that
  // stayed connected are announced after this and put back in it as they come (sdk/themestack.js)
  startThemeStack();
  // apps that bring their own windows back as they start (the Terminal's sessions) must not end up
  // in front of the one the user was using
  const top = [...list].reverse().find((r) => r && !r.minimized && getAppOf(r.app));
  if (top) setTimeout(() => { if (!reapplyThemeStack() && windowsStore.get().some((w) => w.id === top.id)) wmOf.raise(top.id); }, 900);
}

// Changing the language remounts the whole interface (windows, tabs and sessions live in stores and are not lost; a
// window's state held only in React is carried across when its app can: carryAcrossRemount above).
export function LocaleRoot({ children }) {
  const { lang, region } = useStore(locale);
  const rev = useStore(screenRev);
  const key = `${lang}|${region}`;
  if (localeKeyShown !== null && localeKeyShown !== key) carryAcrossRemount();
  localeKeyShown = key;
  // the SDK's own surfaces, each in its layer (sdk/layers.js); the theme's tree is the base
  const at = (name, ...kids) => createElement(Layer, { name }, ...kids.map((k, i) => createElement(k, { key: i })));
  return createElement(Fragment, { key }, rev ? cloneElement(children, { screenRev: rev }) : children,
    at('floating', FloatingWindows),
    at('overlay', SpotlightPanel, LiveSpeechPanel),
    at('popover', ClipboardPanel, EmojiPanel, WindowMenuFallback, KeyMoveOverlay, MaximizeMenu),
    at('modal', SafePrompt, PrintDialog, RestorePrompt, FirstStart),
    at('notification', NotificationBanner, ClipboardToast, RemoteBadge, CaptureCorner, DisplayIdentify, VoicePlayer),
    at('system', HandsPrompt, HandsApprove, HandsConfirm, PermissionPrompt, SharePrompt, Powerbox, MailPickPrompt, KeyringPrompt, BluetoothPrompt, PolkitPrompt, PortalFilePrompt, PortalOpenPrompt, GlobalShortcutsPrompt, ScreenCastPrompt, ShotOverlay, WebAppAskPrompt, WebAppInspectPrompt, WebAppRestartPrompt, VoiceSavePrompt, DisplayConfirm, WebAppMenu),
    at('agent', HandsBanner, HandsCursor, AlmaPanel),
    at('input', OskPanel, ImeOverlay, ThemeSwitchOverlay));   // the style changing: over everything (themeswitch.jsx)
}
// the wallpaper slideshow (0.8.9; a theme turns it on in theme.json: sdk/thememeta.js)
export { SlideshowWallpapers, withDownloadedStills, slideSrc, slideshowPrefs, slideshowPatch, slideshowStop, slideshowCategories, SLIDESHOW_EVERY } from './slideshow.jsx';
export { setLoginStill, setLoginImage, addWallpaperImage, removeWallpaperImage, MotionWallpaper, MOTION_SECTIONS, MOTION_RATES, motionBusy, motionItems, motionThumb, motionPoster, motionDownloads, useCodecs, downloadMotion, removeMotion, fetchCatalogFile, removeCatalogFile, setLoginMotion, variantFor } from './motion.jsx';
export { userVideoProblem, motionCodecs, MAX_SECONDS } from './motionmodel.js';
export { lordosWallpapers, userWallpaperName, USER_WALLPAPER_DIR, warmWallpapers, wallpaperSrc, wallpaperThumb, findWallpaper, wallpaperIdFor, themeDefaultWallpaper, themeWallpaperRef, themeWallpaperFor, wallpaperPatch, displayWallpaperKey, displayLabel, DEFAULT_WALLPAPER, GREETER_WALLPAPER, WALLPAPER_CATEGORIES, STILL_STORE, stillItems, twinItems, withTwinFile, stillThumb, stillStore, stillFiles, refreshStillFiles, downloadedStills, myWallpapers, MAX_WALLPAPER_IMAGES } from './wallpapers.js';
export { appGroup, appMenuItems, runningApps, forceQuit, recentItems, storeUpdates, storeUpdatesCount, storeUpdatesChanged, hideApp, hideOthers, toggleShowDesktop, appSettingsItem, webHelpItems, webAppearanceItem, webUserAgentItem } from './appcontrol.js';
export { windowMenuItems, moveResizeItems, registerWindowMenuItems, alwaysOnTopItem, systemMenuItems, openWindowMenu, openFocusedWindowMenu, startKeyMove } from './windowmenu.js';
// (0.8.9.6.3) "Linux apps: one menu bar": LordOS's menu row in a Linux app's window, and the rule behind it
export { linuxMenuRowShown, useLinuxMenuRow, offersRowToggle, setLinuxMenuRow, linuxMenuKey } from './linuxmenurow.js';
export { runningTheme } from './runningtheme.js';
export { gtkMenusTheme, gtkMenusOn } from './gtkmenusmodel.js';   // (0.8.10) Settings → Appearance → Window options' switch
export { windowMenuModel, themeWindowMenu, cleanWindowMenu, ownMenusWindow, windowMenuAnchor, OPENERS as WINDOW_MENU_OPENERS } from './windowmenumodel.js';
export { setDesktopCount } from './desktops.js';
// the desktop cube (sdk/cube.js, AGENTS.md "The desktop cube"): every theme that lists "cube", community ones too (their
// facade, sdk/themeapi.js, has all of these but cubePatch, the person's own Settings rows: PERSON_ONLY_SDK)
export { cubeOn, cubeSupported, CubeBackground, liveBackgroundOn, cubeAvailable, cubeSwitchEffect, openCube, closeCube, cubeState, cubeKeys } from './cube.js';
export { cubeFaces, cubeWhyKey, cubeRowsShown, cubePrefs, cubePatch, CUBE_WHY, CUBE_QUALITY, DESKTOP_EFFECTS } from './cubemodel.js';
// Apps in a small window (a Workspaces tile): the window's width, a breakpoint and a sidebar that hides (sdk/narrow.jsx)
export { useWindowWidth, useWindowHeight, useNarrow, useSidebar, SidebarToggle, SidebarOverlay, NARROW, MIN_W, MIN_H } from './narrow.jsx';
// Network streams: cameras, IPTV and the Player's addresses through lord-stream (sdk/streams.jsx, sdk/streammodel.js)
export { useStream, saveStreamPassword, STREAM_KEYRING_APP } from './streams.jsx';
export { streamUrlOk, splitCredentials, withCredentials, shownAddress, typedAddress, protocolOf, lowQuality, parseM3U, hostKey } from './streammodel.js';
export { StreamAddressFields, streamFormValue } from './streamfields.jsx';
export { VideoSetup, videoSetup } from './videowidget.jsx';

export { WidgetPicker, widgetPicker } from './widgetpicker.jsx';
// (0.8.9) the first-start desktop chooser and Desktop style's drawn pictures (Settings → Appearance)
export { FirstStart, startFirstStart, firstStartState, useFirstStartOpen } from './firststart.jsx';
export { DesktopStyleThumb, SketchThumb, knownStyleTheme } from './stylethumb.jsx';   // Add widget, in every theme (0.8.8.10)

// A theme's own pointer (0.8.9, Workspaces): the default arrow as a rounded tip in its accent colour ('#RRGGBB'),
// or null for LordOS's black arrow. Only the default pointer changes. startShell puts the black one back for every theme.
// Style packs and app skins (part 4 of the community-themes plan, docs/THEMES-GUIDE.md "Style packs" and "App skins")
export { registerStylePack, registerAppSkins, useStylePack, useStyleParts, stylePack, PackIcon, usePackHas, useSkin, useSkinned, useSkinDraws, SkinRegion, SkinHeader, useThemeFont, applyPack } from './appskins.jsx';
export { APP_REGIONS, STYLE_PARTS, SOUND_EVENTS, TOOLBAR_ICONS, partOn, partPatch, packParts, commandBar, pickCommand, listPane, pickItem } from './appskinmodel.js';
export const setPointerAccent = (color) => { try { return !!lord.input?.pointerAccent?.(color || null); } catch (e) { return false; } };
export { HandsDenyScope, HandsDenyContext, useHandsDenyScope, scopeOf, strongerDeny, scopeProps, DenyView } from './handsscope.js';
