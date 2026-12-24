Better-IN-Q v1.1.2
==================

A quick quest restart tool for Monster Hunter World: Iceborne (15.23.00), made as a game plugin.
It runs with the game, so no separate program is needed. Press a hotkey in the game to open the panel.


■ Required: Stracker's Loader
-----------------------------
dinput8.dll and loader.dll must be in the game folder. Without them the plugin is not loaded.

After installing, "Better-IN-Q 1.1.2 is ready" appears in the chat when you are back at base.
If it does not, check nativePC\plugins\BetterINQ\BetterINQ.log:
  - No such file: the plugin was not loaded (the loader is missing, or antivirus software blocked the dll)
  - The file exists: it shows which step failed

Do not run IN-Q.exe at the same time. Both change the same places in the game.

The panel supports both DirectX 11 and DirectX 12.


■ Controls
----------
Restart quest   Gamepad LB+RB+LT+RT
Reset only      Not set by default. Set it under Settings > Hotkeys (resets without accepting a quest)
Open panel      Gamepad View+Menu (the two small buttons in the middle, Share+Options on PlayStation)
                Keyboard Insert

In the panel:
  D-pad / left stick   Move
  A                    Confirm
  B                    Back (closes the panel on the home page)
  Left                 At the left edge, enters the sidebar. Up / down changes pages, right returns

The panel opens with "Restart" selected, so pressing A restarts at once.
While the panel is open, the game receives no gamepad, keyboard or mouse input, and the mouse can be used on the panel.
After closing it, input returns to the game once all keys are released.


■ Pages
-------
Quest      The quest to restart, the restart button, and "Change quest" (grouped list)
           Search by quest name or quest ID
           Quest set to "None": the restart hotkey applies the equipment, items and meal of the set in place, without restarting
Sets       A set = equipment loadout + item loadout + meal + quest, all applied on restart
           Loadouts are chosen from the ones saved in your game
           Open a set and press "Confirm" to use it. "—" leaves that part unchanged
           Meal set to "Current meal": keeps the meal you ate yourself after a restart
           "Apply now": uses this set and applies the equipment, items and meal immediately, without restarting
           Reorder: drag with the mouse, or select and press LB / RB (keyboard Ctrl + Up / Down). Meals work the same way
Meals      Health, stamina, attack, defense, elemental resistance and three Felyne skills
           Open a meal and press "Confirm" to eat it on every quest
           "Also use on normal departures" off: the meal is only applied after a restart or gear change by the plugin
           On: the selected meal is used on every quest
Settings   Restart mode (restart directly / return to base, then accept / accept only), Wingdrake start,
           shorter black screens, quick reset, language (中文 / English / 日本語), panel opacity, hotkeys
           Hotkeys: select a box and press A, press the keys you want, then release to save
           While recording, press only X (gamepad) or Delete (keyboard) to clear the box

           Update to latest version: at the bottom of Settings. Downloads the latest version from GitHub and takes effect after restarting the game
           It only goes online when clicked. If GitHub cannot be reached, download the update manually

Settings are saved to nativePC\plugins\BetterINQ\BetterINQ.ini.
The plugin creates this file on its first run. Updating does not change it.


■ Differences from the original IN-Q
------------------------------------
- It is a game plugin, so it no longer fails to detect the game
- Item loadouts are applied correctly after being sorted in the game
- "Link radial menu" changes only 1 byte (the original also changed the 3 bytes after it)
- The mantle no longer comes off at the start of Fatalis (the original author's 1/15 fix, always on)
  If another mod changes the same place, such as MantleRemover, this fix is not installed and that mod takes priority


■ Credits
---------
The core logic is ported from the CheatEngine version of IN-Q (INQ.CT):
  Original author: 年糕狗三世 (Bilibili BV1yz2PBNEWn), who allows redistribution with fixes and new features
  CT translation into Chinese and modifications: QCanon
The panel uses Dear ImGui (MIT License, see the Dear ImGui license file in this folder)
