# v1.6.0-beta.13
FIXES:
- playback loading issue
- playback choosing the wrong best attempt when there is backwards teleportation
# v1.6.0-beta.12
CHANGES:
- position forcing system forces deltas to fix follow player object offsets
- hide testmode text during playback
FIXES:
- playback speed startpos fix
- startpos giving rewards after stopping playback
- error popup for some editor levels
# v1.6.0-beta.11
CHANGES:
- Include noclip attempts in playback default enabled
ADDITIONS:
- Broader corruption repair system
FIXES:
- Mobile playback wave trail issue
# v1.6.0-beta.10
- Better auto save repair
# v1.6.0-beta.9
CHANGES:
- Did a bunch of nonsense to make the mod give you basically no delay even on insanely high fps frame perfects (like king von)
- Bunch of playback performance improvements
- Playback backend is smarter and more compatible for when I fully support platformer mode in the future
ADDITIONS:
- Noclip attempts are flagged and sortable
- Auto repair for corrupted save files
FIXES:
- Save file safety (auto catch invalid percentage values)
- Testmode state for startpos
# v1.6.0-beta.8
FIXES:
- normal playback forcing safe mode to remain enabled after stopping in some situations
# v1.6.0-beta.7
- leaving a level no longer saves current attempt (previous death is still saved)
# v1.6.0-beta.6
- playback toggle no longer saves current attempt (so you can correctly view the recent run and not the 1 second attempt after death)
# v1.6.0-beta.5
- practice mode recording fix
# v1.6.0-beta.3
- iOS sound effect crash
# v1.6.0-beta.2
- Android crash fix and overall file safety
# v1.6.0-beta
- FULL CODEBASE REFACTOR (this was pain and suffering)
- Migration to geode v6 (pain and suffering)
ADDITIONS:
- UI redesign (will probably make more changes)
- Added some settings to the UI (were only in mod settings before)
- Added better ghost preview (will improve later)
- Indexed APX metadata catalogs to vastly improve level load times when you have tons of attempts (only loads small catalog)
- Select all button in practice replay

FIXES:
- Death markers not clearing properly
- Death markers not mirroring properly
- Repeated building of attempt lookup indexes during preloading
- Improved safety with replacing APX files
- Ghost shifting when distance it set to 0
- Real player not correctly switching normal and mini size
- Dual mode detection
- Ghost text position menu not hiding the pause menu

CHANGES:
- Faster attempt preloading
- Better Attempt Manager performance with cached data and whatnot
- PlayerObject capacity can be changed while playing
- Probably more stuff I forgot about during the refactor

# 1.5.7
FIXES:
- Crash fixes
# 1.5.6
- High TPS replay precision is not the default to help performance
# 1.5.5
FIXES:
- Not recording sometimes
- Practice mode playback camera bug when there's a dual
# 1.5.4
FIXES: 
- iOS crash since iOS playerObject setVisible hook is evil
# 1.5.3
FIXES: 
- Hitbox positional issues (especially in wave)
# 1.5.2
ADDITIONS:
- Practice playback menu for selecting which runs to use
FIXES: 
- Wave trail wackiness in practice playback (on attempt transition)
- Wave trail draw issues in playback when using hide player
- Mod conflicts
# 1.5.0
ADDITIONS:
- Separate custom colors for player 1 and 2
- On screen text counting deaths, alive attempts, or custom text
- Death markers (Red X where each attempt died during playback)
- Import/Export and merge ability for attempt saves (APX files)
- Cheat detection changes and compatibility

FIXES: 
- Counted attempt as noclip if it passed through a spike during end animation (which was wrong)
- Crash when changing to fullscreen
- Click replay offset issue
- Wave trail visuals (CBF still makes it weird)
- Hopefully fixed some weirdness with the Attempt Manager but who knows
- Dual player 2 visible before it should be
- Reverse wave not recording points correctly
- Don't let user delete session while recording it
- Dual wave visual trail bug when teleporting
- Player 2 plays death effect too

CHANGES:
- Using custom scroll implementation instead of a package for the Attempt Manager
- Safer PlayerObject creation optimization
- Stable ID for custom levels (instead of name based)
# 1.4.62
- FIX: Crash fixes
- FIX: Ghost offset fix
- CHANGE: Real player plays death effect and audio when enabled
- FIX: Ghosts that completed the level vanish instead of dying at the end
# 1.4.60
- FIX: Dual ghost showing up before entering dual
- FIX: Dual wave trail teleport fix
- Attempt Manager crash fixes
# 1.4.58
- FIX: Ghost wave trail when wave trail drag fix mod is enabled
- FIX: Replay after deleting most recent attempt in saved levels
- FIX: Mirror portal bug relating to the player during recording
# 1.4.57
- Added a whole new UI to delete specific attempts (exporting/importing coming soon)
- Stuff to try fixing the mirror portal replay wackiness (still WIP)
- Wave trail fix and mod compatibility stuff
- When replaying "recent", the real player now reflects the furthest attempt out of the recent n you preload. Before it was the best for the level regardless.
# 1.4.56
- FIX: Custom saved levels record and save correctly
- FIX: Bunch of small stuff
# 1.4.55
- FIX: Overhaul of the click, position, and wave trail logic (hopefully the wave trail stops being a menace).
# 1.4.54
- Player spawn flicker is annoying for player visibiloty so I'm disabling it when the mod is enabled
- When completing a level with the playback, now the player goes to the end and the endscreen shows up like normal (still doesn't count as completion to GD or Death Tracker)
# 1.4.53
- FIX: Dual vanishing issue maybe fixed
- FIX: Shows all practice deaths (including ones used for the replay sequence)
# 1.4.52
- FIX: The wave trail has been given 200 hours community service for how hard it's been to get working correctly (still some issues but oh well)
# 1.4.51
- FIX: more wave trail fixes
# 1.4.50
- FIX: Calculates player clicks and state over all frames since last update (fixes accidentally skipping a frame of click or wave update)
- FIX: Did the same for the ghost waves
# 1.4.48
- FIX: Click and frame alignment fix (was 2 frames off)
- FIX: Wave trail overhaul (all fixes only apply to new recordings)
- FIX: Ghosts now reflect correct P1 P2 colors when different (will fix wave color soon)
- FIX: Glow color now works on ghosts
- Separate dual icons for ghosts sounds annoying to impliment so maybe I'll do that when I have more time
- FIX: Massive fix of the start timestamp for startpos, but requires offset math for pre-update attempts (meaning slower loading for old attempts)
- Be aware old practice runs from start positions no longer work (you must record new ones for now, might be able to fix later)
- FIX: Bunch of other stuff that would take too long to explain
# 1.4.47
- FIX: Wave trail sliding issue on gravity switch
- FIX: Ghost visibility bug in practice playback
- FIX: MASSIVE lag fix when using custom death sounds
# 1.4.46
- FIX: Ghosts not resetting properly on restart (leading to many not showing up after restart)
- FIX: With max ghost offset, negative ghosts could be off the screen, now they wrap around to positive
# 1.4.45
- Preload changes: best mode default, set real player objects in reverse order (earliest deaths appear first)
# 1.4.44
- Sort of fixed some of the camera weirdness with teleporting while replaying, but its still janky
- FIX: Preloading 1 attempt now only does the real player and no ghosts (before it did real player and 1 ghost)
- FIX: Practice replay not loading all needed data
- FIX: "Only attempts that passed N%" fixes
# 1.4.42
- Fix: noclip detection issue with start positions
- Fix: blocking preload popup when no start pos attempts exist
# 1.4.41
- Fix: double clicking issue when not in two player mode in dual
- Fix: ghost wave trail staying visible after ending playback
- Fix: preload issue where it would sometimes not detect some attempts
- Fix: dual ghost death visibility issue
# 1.4.36
- New Toggle: Don't record Noclip Attempts (only works for normal attempts, not practice mode)
# 1.4.33
- Using playback on a level and completing it no longer counts for Death Tracker
- Time warp on death for replays
- Dual Ghost visibility fix
# 1.4.31
- Less recording delay for players who want minimal input delay
# 1.4.30
- Fixed visual bugs for wave trails for ghosts and the player
# 1.4.29
- Only load Attempts into memory when needed
- Way more accurate RAM estimate (includes attempt data + player object size)
# 1.4.28
- Fixed practice session overwriting bug
# 1.4.27
- Can now specify to load the best, most recent, or randomly from attempts
# 1.4.24
- Detection of corrupted attempt files when loading
- Avoids counting level resets done by the mod as attempts
- Full overhaul of the practice recording system
- Fix to make object pooling consistant on reset
# 1.4.23
- Yet another crash fix
# 1.4.22
- Crash fix (thank you MagLight for the help debugging)
- RAM indicator fix
# 1.4.21
- 42.86% less memory used by loaded attempts due to dynamic quantization. Runs 5% slower now :(
# 1.4.20
- UI scaling fix for that one tablet user
- Softlock fix
# 1.4.19
- High attempt count playback ghost primming fix (massive lag reduction on insane replays)
# 1.4.18
- Smaller file size for saves (3.5x smaller using quantization and keyframes with offsets)
- Small practice recording fix
# 1.4.17
- We on Geode now!