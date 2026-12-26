# v2.30.12
## Changed
- Opening the menu, switching tabs, picking a stage and pressing buttons now end with a small, soft bounce.
- The Geode mod list setting is now a small on and off switch next to the terminal button, called appear in geode modlist. Hiding Afterflow no longer opens a message.
- Grey text is lighter in the glass and frosted styles, so it is easier to read.
- The tutorial and update buttons look like the import and export buttons next to them.
- The icon and text of the custom and remove buttons are centered, and custom has one plus sign instead of two.

## Fixed
- The number boxes on the stage page had a second, square box on top. They and the rename field are now one rounded box, with an edge that lights up while you type.
- Faint dark squares in the corners of the panel in the glass and frosted styles.

## Removed
- The credits page.

# v2.30.11
## Added
- The version number next to the Afterflow title.
- The rename box, the log and the update messages now follow the panel language.

## Changed
- New glow and shadow around the panel, the logo, popups and the pause button, without stripes or rings.
- Round corners, circles, sliders and borders now have smooth edges.
- The logo is sharper at small sizes and uses both colors of a gradient theme.
- Seasonal themes have real snowflakes, and the snow is easier to read through.
- The dot next to buffer on has the color of its text.

## Fixed
- About 45 wrong or unclear translations in Spanish, Vietnamese and Russian.
- Russian, Vietnamese and accented letters were too small in the tab names and titles.
- The scroll bar of the log was hidden behind its card.

## Removed
- Unused code, icons and scripts.

# v2.30.10
## Fixed
- Buffering stopped after you paused a level or opened the Afterflow menu, and only came back on the next attempt. It now comes back right after you resume.
- A click that already hits its orb and leaves time for the next click is no longer held back to look for a safer moment.
- An early orb click stays down until its orb fires, even if you let go sooner (cube and ball).

## Changed
- Fewer gradient themes: ember, prism, cosmic, jade, bubblegum and arctic can no longer be picked. If you use one of them, you keep it until you choose another.

# v2.30.9
## Fixed
- Orb clicks that did not register: an early click waits for its orb as long as the stage allows again. Since v2.30.4 it was cut off at the window on the Orbs page.
- A click that would hit an orb is no longer delayed past that orb.
- Orbs you only pass at the edge, dash orbs included, are no longer ignored when missing them means a crash.
- An orb click is now saved when it keeps you alive clearly longer, even if you need another click soon after.

## Changed
- The window on the Orbs page now only limits how far a click that already hits its orb can be moved.

# v2.30.8
## Added
- Geode mod list switch in settings: hides Afterflow from Geode's mod list while it keeps working. Tap it again to bring it back.
- Afterflow only hides while you have a way to open its menu, so you can always turn it back on.

## Changed
- The buttons at the bottom of settings now fill the full width and line up with the rows above.

# v2.30.7
## Added
- Update button in settings: checks for a new version right away and tells you if you are up to date.
- The update alert can also show inside a level when you press the button, but never while you are playing.

## Changed
- Status messages in settings, like exported to clipboard, now show to the right of the seasonal themes.
- Each step of an update check gives up after 15 seconds.

## Fixed
- On PC, closing a popup while the Afterflow menu was open could leave the menu ignoring clicks.

# v2.30.6
## Added
- Seasonal themes, in their own row below the gradients: christmas, evergreen, candy cane, snowfall and blizzard.
- Falling snow inside the panel on all five seasonal themes.

## Changed
- The theme rows in settings sit slightly closer together to make room for the new one.

# v2.30.5
## Fixed
- Opening and quickly closing the Afterflow menu in a level no longer freezes the game: the level resumes, and the pause menu and exiting work again.
- Closing and quickly reopening the menu no longer leaves the level stuck on pause.

## Changed
- Afterflow only resumes a level that it paused itself.

# v2.30.4
## Added
- Custom stages can be renamed: select one and type in the rename box, so c1 can be called blatant.
- Afterflow has its own alerts in your theme colors, replacing the Geometry Dash ones.
- Updating shows a real 3, 2, 1 countdown before the restart, and a themed download screen.
- Config export and import now include custom stages and their names, gamemode ticks and orb settings.

## Changed
- Orb clicks that already hit their orb are no longer delayed because an earlier orb needed it.
- Orb delays never go past the active stage or the window set on the Orbs page.
- Imported tuning values are kept after entering a level or restarting.
- Hotkeys do not fire while you type in a panel text box.
- The controls message no longer pops up during an update.

## Fixed
- The search no longer gives up early when several delays crash at the same moment.
- Dual mode: player two's ground state no longer affects player one's clicks.
- A button could stay held or released after pausing or turning buffering off.
- The update screen could crash or stop the restart if the scene changed during a download.
- The logo follows the theme color correctly.

## Removed
- The same-crash early stop in the delay search.
- The Geometry Dash alert boxes and the old fixed restart text.

# v2.30.3
- Spam guard now works in every gamemode, including cube, robot and spider.
- Clicking over the limit no longer buffers anything: queued inputs are dropped and clicks play raw.
- Orb clicks now count toward the limit.
- Bumped version to `2.30.3`.

# v2.30.2
- Removed the ghost preview feature and its two settings.
- Bumped version to `2.30.2`.

# v2.30.1
- Wave: the search no longer gives up after four delays that crash at the same moment.
- Wave: long delay stages are no longer cut off by the per-click simulation cap.
- Slow predictions in heavy levels get at least 50 ms before being abandoned.
- Removed the 2.30.0 check that skipped buffering when a ghost looked unready.
- Bumped version to `2.30.1`.

# v2.30.0
- **Version jumps to 2.30.0 so 2.29.x installs are offered updates again.** 2.29.x compares as newer than 2.3.x, so those installs were never told to update.
- Buffering is skipped, and the click plays raw, if a simulation ghost is missing its sprites or trails.
- Bumped version to `2.30.0`.

# v2.3.15
- **Android level-entry/respawn crash actually fixed.** 2.3.14 deferred ghost creation, but creation still built ghosts with suppressed streak setup, so other mods' `PlayerObject::init` wrappers (QoLMod's LongerStreak) dereferenced null trail fields right after ghost creation — entry crashed a few frames in, and every death-respawn crashed the same way (pausing before the first ticks aged the deferral past the dangerous window, which is why that workaround helped). Ghost construction now runs vanilla streak setup so trails exist from the start, deferred creation only fires after the entry/respawn settles for a couple of update ticks, and creation is hard-blocked inside init/resetLevel chains (the player-update fallback could otherwise fire mid-reset while the real players were being rebuilt).
- Bumped version to `2.3.15`.

# v2.3.14
- **Android level-entry crash fixed.** On Android, `PlayLayer::resetLevel` also runs inside `PlayLayer::init` (via `setupHasCompleted`), before the real players exist. Creating the simulation ghosts there crashed inside streak initialization (QoLMod's LongerStreak field access on the half-built streak) — every level entry died instantly. Ghost creation now defers to the next update tick on respawns too, exactly like level init already did, and refuses to create against a layer with no real player instead of crashing.
- Bumped version to `2.3.14`.

# v2.3.13
- **Jump -> orb arcs over gaps now buffer (the yellow-orb-in-the-gap case).** Orb alignment only probed ~12 ticks ahead and simulated a median-tap hold, so an orb reached at the end of a jump arc was invisible to the buffer — you ran off the edge and fell. Probing now scans up to 44 ticks, candidate searches hold until orb activation and then confirm with a realistic release shortly after the touch, and the delivered hold floors at that confirmed length. The ground-save search likewise retries a delay holding through a touched-but-unheld orb, and floors its delivery the same way. Also fixes a stale intended-orb pointer from failed alignments rejecting legitimate saves in verification.
- Bumped version to `2.3.13`.

# v2.3.12
- **A ground click near a gap with an orb no longer loses your jump.** If an orb was touching the player at click time (e.g. an orb in a gap at the edge), orb alignment could delay the press past leaving the ground; if the orb was then missed, the jump was swallowed entirely. Grounded clicks (with ground-align off) now only accept an aligned press that still fires while grounded in simulation; otherwise the normal jump path runs.
- Bumped version to `2.3.12`.

# v2.3.11
- **Cube blue (gravity) orbs buffer reliably now.** Orb-aligned presses are simulated with a median-tap-length hold, but a quick physical tap delivered a much shorter hold — often releasing before the player even reached the orb, so hold-to-activate orbs intermittently missed depending on tap length. The delivered hold for orb-aligned presses now floors at the simulated hold length; longer holds are untouched.
- Bumped version to `2.3.11`.

# v2.3.10
- **Disabling ghost preview now actually disables it.** Recording was gated by the setting, but advancing was not: a previously recorded preview ghost kept replaying indefinitely, and the setting had no change listener, so toggling it off in settings left the cached state stale until the next level load. The preview now drops its ghosts immediately when disabled, both in the per-frame advance and via a live setting listener.
- Bumped version to `2.3.10`.

# v2.3.9
- **Pause menu button no longer vanishes after a split-second flash (mobile).** The delayed re-anchor in `PauseLayer::customSetup` used the button layer's content size (the full screen) as the icon size and called `setPosition` on the whole full-screen layer, throwing the icon hundreds of pixels off-screen 0.02s after it was placed correctly. It now uses the real icon size and `settleAt` (moves only the icon, keeps dragged positions, clamps to the safe area). Shadow mode was not the cause.
- Bumped version to `2.3.9`.

# v2.3.8
- **No more stray ghost icons floating in the level.** The qualified `CCNode::setVisible(false)` used since the Android art fix bypasses `PlayerObject::setVisible` — the override is what hides `m_mainLayer` and the icon/vehicle sprites — so simulation ghosts left their art visible at the last predicted position. Sim ghost art is now hidden directly (creation, state copy, and sim exit); preview ghosts stay visible on purpose.
- Bumped version to `2.3.8`.

# v2.3.7
- **Clicking no longer crashes the game.** Suppressing `setupStreak` on ghosts left the trail nodes (`m_regularTrail`/`m_shipStreak`/`m_waveTrail`) null, but `PlayerObject::setPosition` dereferences them unconditionally and `copyAttributes` virtual-calls `setPosition` on the ghost during every state copy — the first click read `[0x0]` inside `setPosition`. Ghosts now get their trail nodes created for real once at creation (and defensively at every state copy); teardown already nulls those fields before the nodes are freed.
- Bumped version to `2.3.7`.

# v2.3.6
- Hardening after the Mega Hack level-entry crash: **all** ghost-suppressed effect hooks (`setupStreak`, particles, circles, rotations, streak fades, complete effect, …) now run at outermost priority, so no other mod's handler ever executes on a ghost. Also creates the deferred ghosts from `PlayerObject::update` as a fallback for layers that bypass `PlayLayer::update` (editor playtest).
- Bumped version to `2.3.6`.

# v2.3.5
- **Windows + Mega Hack: no more crash on level entry.** Creating the buffer ghosts inside `PlayLayer::init` ran Mega Hack's `PlayerObject::setupStreak` hook on them while its per-level state was still uninitialized (write to `0x1B8`). Ghost creation is now deferred to the first `PlayLayer::update`, after the whole init hook chain has returned, and the `setupStreak`/`addAllParticles`/`updateSwingFire` suppression hooks now run at outermost priority so other mods' handlers never execute on ghosts at all.
- Bumped version to `2.3.5`.

# v2.3.4
- **Android: no more null deref entering a level.** `PlayerObject::setPosition` unconditionally dereferences the icon/vehicle/bird/robot/spider sprites, but a ghost created during `PlayLayer::init` on Android can have null art fields (icon kit/textures not ready yet), so ghost creation crashed the game on level entry. Ghost creation and state copies now use the plain `CCNode` setters until the art exists, forcing `updatePlayerArt` once to create it; physics is unaffected (it reads the copied `m_position` member, not the override's sprite propagation). preview placement uses the same guarded setter.
- Bumped version to `2.3.4`.

# v2.3.3
- **ghost preview teardown: null ghost pointers into whole effect subtrees before freeing them.** preview ghosts parent their main layer (batch nodes, toggle containers) into the live level, and teardown only nulled fields pointing at direct layer children; descendants could be freed while ghost fields or the particle dict still pointed at them, surfacing later as a silent double-release (the preview-on silent death right after the form log). teardown now walks entire subtrees (preview main layer and the simulation render layer) nulling fields/dict entries first, and the detach step nulls fields even when the particle dict is missing.
- **orb timing: adopt a sustained non-default tick rate instead of sitting on the default forever.** the tick average rejected any dt more than 30% away from the initial 0.25 forever, so at any other update rate (once-per-frame updates, different TPS) every queued delay landed scaled by the wrong factor. outliers now adopt after a 30-call streak; single hitch frames still can't poison searches.
- **simulations: budget abort checked every 8 ticks instead of every 64**, so one dense click can't overshoot the budget by a long tick batch and deliver the input late.
- removed a dead `$modify` constructor (modify classes are never instantiated, so it never ran).
- Bumped version to `2.3.3`.

# v2.3.2
- **stability: level exit teardown can't drop the wrong level's ghosts or double-release effect nodes anymore.** `PlayLayer::onExit` fires twice per quit (transition start + cleanup); ghost drops are now keyed to the owning layer, so the second fire can't kill a fast-re-entered next level's ghosts mid-play (buffering silently dying). teardown also nulls every ghost effect field (including `m_robotFire`) that points at a layer child before the bulk cleanup frees those children, captures the render layer before the release loop instead of re-reading state after ghost destructors ran, and keeps effect spawns suppressed through the whole teardown/construction window instead of only while the slots are assigned. five leaked retains per simulation are gone: `copyAttributes` in 2.2091 copies no dictionaries/arrays at all (scalars, points, a double and toggles), so the retains the old guard added before it just leaked. the one field vanilla's destructor releases that the mod copies by hand (`m_maybeLastGroundObject`) now transfers a retain instead of borrowing the real player's ground object, the robot/spider batch nodes are nulled with the other effect fields at teardown, and preview ghosts no longer leak their main-layer subtrees into the live level.
- **stability: slow-motion preview re-entrancy holes closed.** two unguarded spots where vanilla toggle/teardown hooks could clear the preview trail or free the preview ghost mid-frame (reading the trail's last frame after a teardown cleared it, dereferencing the ghost right after mode toggles) now re-validate before use. preview state is cleared before preview ghosts are released, and a reused preview ghost now detaches its previous effect nodes instead of accumulating orphans in the live layer all session.
- **stability: the update check no longer builds popups from its web worker thread** (it raced the render loop from the menu - the silent-death signature), and a re-entered overlay re-registers itself so a duplicate overlay can't be built into the same scene. practice restarts (`resetLevelFromStart`) now reset hold/input state like normal respawns do.
- Bumped version to `2.3.2`.

# v2.3.1
- **stability: the long-session freeze-then-silent-death is fixed.** the slow-motion ghost preview ran vanilla update code on the live game layer (a divide-by-zero-velocity path, unsuppressed form toggles and spawned effect nodes left under the layer), and every buffered orb click re-armed it — which is why deaths clustered right after inputs. the preview now runs suppressed with copied frames and bounds/NaN guards, and its effect spawns are suppressed like the simulation ghosts.
- **stability: ghost teardown no longer double-releases effect nodes.** `copyAttributes` is a shallow copy, so ghosts ended up owning the real player's particles and collision logs; at level exit the ghost destructor freed them again (the windows access-violation and android scudo double-free reports). ghosts now keep exclusively-owned logs/particle arrays across copies, particle siblings are detached before release, and the state slots are nulled before teardown so a re-entrant hook can't release twice.
- **stability: searches can't stall the game anymore.** the click budget is now enforced mid-simulation (abort inside the tick loop, plus a per-click simulation cap) instead of only between candidates, so one dense press can't freeze the main thread for a second and then die from the late input. simulation restore/flag-clear is guaranteed on every exit path via an RAII guard.
- **stability: respawns rebuild the simulation ghosts** the way level init does, instead of reusing them with poisoned internal state, and the spam streak, orb-delay learning and tick measurements reset with the attempt. a buffered press's release shift now expires with its burst, and rapid taps can no longer compress a saved delay to an immediate press.
- **editor: fast escape-exit from playtest no longer crashes.** ghosts are detached from the dying layer before the base exit hooks run, instead of release-only teardown leaving zombie player objects in the editor.
- **mobile: the logo/button no longer disappears and stays hidden.** pause-menu visibility is now derived fresh instead of a latched flag that never cleared, re-asserted every tick and layout, overlays are detached properly across scene changes, and a one-time migration restores the button-on/shadow-off defaults for upgraders whose saved values defeated the new defaults. the pause-menu button is also size-clamped for touch and re-anchored after layout settles.
- Bumped version to `2.3.1`.

# v2.3.0
- **new panel style: minimal (the new default).** flat matte shell and card with hairline borders, no glow halo, no rim light, solid accent tab pill and solid filled buttons. the style cell in the settings tab now cycles classic → glass → minimal; a new `panel style` setting mirrors it, and the legacy glass switch still works (it now defaults off, so fresh installs land on minimal). existing explicit glass/classic choices are preserved.
- Bumped version to `2.3.0`.

# v2.29.10
- **the footer chips are gone.** the console/wave/path status chips under the card are removed (creation, drawing, hit targets and the tutorial line); the terminal shortcut stays on the right of the strip. The default primary color was already purple (`#A855F7`) in the manifest — the shipped about page table that still listed the old defaults is synced now.
- **glass shows up on the first open by default.** the deck is now rebuilt automatically when its backdrop lands (not only when the shaders do), the shell frosts as soon as the shaders exist, backdrop asks are retried immediately on panel open instead of waiting out the failure cooldown, and in levels a missing backdrop is re-grabbed from the panel tick (throttled) instead of waiting for the next open.
- **mobile stutter after backgrounding is addressed.** returning to the app after a suspend can leave dead GL handles behind (programs/backdrop), which the panel then binds every frame. A tick gap over a second now invalidates the glass programs and backdrop so they rebuild cleanly on return.
- Bumped version to `2.29.10`.

# v2.29.9
- **bug patch: the panel could render as bare labels floating over the raw game (seen on iPad).** glass surfaces are recorded into a batch that draws nothing until the frosted backdrop capture exists. When that capture is pending or keeps failing, every surface (shell, card, chips, buttons, tab pill) vanished and only the text remained, sharp over the pause menu. The batch now falls back to flat tinted fills whenever the backdrop isn't ready, so the panel always reads as a panel. Log rows are also scaled before they're measured now, so line fitting no longer truncates against the previous row's scale.
- Bumped version to `2.29.9`.

# v2.29.8
- **bug patch: clicks went missing or way too late after the 2.29.7 audit fixes.** the pad/collision snapshotting added for sim isolation ran a `typeinfo_cast` plus hash bookkeeping for every interactable on every simulation tick of every candidate search, and the ghost began copying whole containers (force-touch map, potential-slope map, follow floats) on every candidate sim — on object-dense levels that burned the input budget many times over inside every click, so clicks landed frames late or felt swallowed entirely. The snapshot gate is now a plain type-mask check for plain pads and collision triggers only (no cast, rings/portals keep their existing activation-gate snapshots), force (modifier) blocks are out of the sim collision set again, and the per-sim container copies are gone (the cheap scalar copies and checkpoint isolation stay). Prediction results are unchanged. Input handling is back to its pre-audit cost.
- Bumped version to `2.29.8`.

# v2.29.7
- **the floating button can be turned off for the run and for the pause menu separately.** there is one draggable af button and one switch for it, so it was either in the way of the play button during a run or missing from the pause menu where you actually go to open the panel. It's now two settings, `floating af button in game` and `floating af button in pause menu`, and the button follows whichever screen is up. Both are on phones only and the pause menu one is on by default so the panel stays reachable there.
- **the button no longer eats the play button.** the float sits above the game, so its touch comes first: wherever it covers a play button a quick tap was swallowed and turned into a panel open. On a phone the float now leaves a fast tap to the game when it is sitting on one of the game's own touch controls, and a hold still opens the panel; dragging it away keeps being a normal drag. This is on top of the two switches above, so neither has to be fought with.
- **the panel keybind works on a phone.** geode's keybind settings are only fed on desktop, so on ios an assigned key could be set and then never fire. The same presses are now read straight from the input event there, so a keyboard (or anything else that sends key presses) opens the panel on mobile too. The loader's own path is still what runs on the desktop, unchanged.
- **bug fixes from a full audit (startup, prediction and panel).** the credits roles pointed into dead `tr()` temporaries and could crash or print garbage when opened; the terminal button, status chips and their hit targets were scaffolded but never built, so the terminal was unreachable from the panel (they are back in the footer strip, terminal gated by `terminal-enabled` as before); the pause menu could show two AF buttons at once (the overlay float and the pause layer's own button) — the float now stays out of the pause menu; the in-game float's tap-over-a-game-button guard looked for the ui layer in the wrong place and the touch was swallowed anyway, so the press is now handed to the game for real; surface/text color, glow and both mobile button switches now apply live instead of on the next rebuild; button, tab and stage-description labels are fitted to their slots so translations stop spilling over neighbours; the settings hairline no longer cuts through the font cell; pressing outside the panel and dragging in no longer closes it on release; a window resize relayouts the deck immediately; the game resumes after the close animation instead of underneath it; the first-launch intro's retry budget resets per popup instead of once per process; and non-English status lines (copied, import/export feedback, the log counters) are translated now.
- **prediction fixes.** a verified save was rejected whenever the orb alignment pass hadn't run (grounded clicks that arc into an orb), so those saves are back; pausing mid-delay no longer replays a stale finger as a phantom press on resume; two-player levels no longer share one input queue between both players (they play raw rather than firing the wrong player's button); pads and gravity portals touched by simulation are snapshotted and restored like rings always were; the orb alignment pass respects the click budget like every other search; queued inputs can no longer collapse onto the same tick, and mid-tick releases use the same tick math as presses; a failed editor init no longer wedges the keybinds off in the menus; ghost creation failure no longer leaks a player object; and the ghost now copies the remaining 2.2091 player fields (slope snap state, reverse cooldown, ball roll and friends) instead of starting sims from the previous attempt's leftovers.
- **second audit pass (re-verification + bug hunt).** ghost simulations can no longer place practice checkpoints (checkpoint placement is gated in-sim and the checkpoint state is copied to the ghost); collision triggers touched by simulation are restored like pads; gravity portals are no longer pre-snapshotted in a way that blocked their in-sim activation; the ghost also copies force-touch/lock/out-of-bounds/follow state so sims stop inheriting the previous candidate's leftovers, and force (modifier) blocks now take part in simulation; the pause-menu AF button ignores touches while hidden; a real touch arriving while the floating button holds a forwarded tap now owns the input (the float no longer releases under another finger, and its forwarded taps always go to player 1); death no longer leaves a stale real-input flag; sim snapshot pointers are cleared on teardown; the hand-edited-save parsers can no longer overflow; and the deprecated player-field aliases were renamed to their 2.2091 names. The updater now refuses anything that isn't a real package (zip signature + size) before overwriting the installed mod, and a declined update overlay no longer wedges downloading forever; a transient shader-build failure retries after a cooldown instead of disabling glass for the whole session; the Windows terminal only ever raises/closes its own window (pid-checked by title match) and a re-press while it's still starting no longer kills it; the mac terminal verifies the pid file's process is really the viewer and clears stale close triggers on launch; the POSIX terminal log is capped; and UI regressions from the first pass are fixed: an outside tap survives finger roll again, dragging the float no longer holds the game button down, multi-touch on the float keeps one identity, the deferred resume is generation-checked, the launcher derives pause-menu state instead of trusting a possibly-missed edge, setting changes coalesce into one deck rebuild, open log/credits sheets survive rebuilds, and stage-key capture no longer overlaps tick typing.
- Bumped version to `2.29.7`.

# v2.29.5
- **one package, for geometry dash 2.2091 on geode 6.** afterflow no longer ships a second build for gd 2.2081 on geode 5.11.2. That build was compiled against a different geode api, and the difference isn't cosmetic: `geode::TextInput`, `EventCenterGlobal`, `createQuickPopup`, `WebRequest::timeout`, `file::writeBinarySafe` and `utils::game::restart` changed between the two lines. So a 5.11.2 binary imports symbols the 6.x loader doesn't export and a 6.x binary imports symbols 5.11.2 doesn't export. Loading the wrong one is refused by the dynamic linker before any mod code runs, which is the `unable to load the dylib` error on ios and a missing symbol on the desktop.
- **the wrong package can no longer be installed by accident.** the release carried two files whose names differed by one suffix, and the updater picked between them by the game version compiled into the binary. There's one file now, `afterflow.prsevend.geode`, and the in-game update always downloads it.
- **a geode 5 sdk is a hard error at configure time** instead of quietly producing a binary that can't load on the loader it was made for. Every geode 5 branch in the source is gone rather than left behind as dead code.
- If you are on gd 2.2081 or on geode 5.x, this is the last release that doesn't support you: install geode 6.0.0 or newer with gd 2.2091 and afterflow will install from the same file.
- Bumped version to `2.29.5`.

# v2.29.4- **the package could fail to install on ios even though it carried an ios binary.** geode does not search a package for something that looks like an ios build: it builds the file name itself from the mod id, so on ios it asks for exactly `afterflow.prsevend.ios.dylib`, and if that entry is not in the archive the mod installs as broken with "unable to find platform binary under the name...". the release package has that entry and it is a genuine arm64 ios binary, so the binary itself was never the problem; what was missing was any check that would have proven it. the release pipeline now inspects the packaged files themselves instead of assuming a green build means a loadable one: a new check re-derives the expected binary name from `mod.json` the same way the loader does and fails the release if any declared platform is missing its file (this also catches entries that are present but hidden behind a path or a trailing slash, which the loader treats as absent), and another new check reads the mach-o headers and fails if the ios file is not actually an ios binary or the mac one is not a mac binary.
- **if it still refuses to load on a phone, the fix is in reach.** uninstall afterflow completely and reinstall from the latest file: a half-extracted package leaves a stale cache behind that the loader will keep trusting. If it still fails, the error line in geode''s log names the exact file it wanted, and that name against the package listing is enough to settle it.

# v2.29.3
- **glass mode opened without its frost.** the panel draws its surfaces through two shaders that are compiled from source, and they were compiled the first time a surface was drawn - which on the first frame of a launch is inside the deck build, at the exact moment the menu comes up. That's the window the panel was built in when it last crashed on ios, so the compile now happens one main thread tick later, from a queued call, and never from inside a draw or a layout. The logo's tint shader was built in a constructor the same way and moved with it.
- **the first open of a launch could show the panel unfrosted.** while those shaders don't exist yet the deck has to draw with the solid classic fills, and it was still asking for the glass alphas: a 20% transparent surface with nothing blurred behind it, so the sharp art of the menu showed straight through the header - the panel looked torn open until you switched to classic and back, which is what rebuilt it with the shader already loaded. The translucent alphas are only used once the shaders are live, and the deck rebuilds itself into the glass look the moment they are, so the panel is frosted on the frame it opens and no toggle is needed.
- **the backdrop is grabbed when it can be grabbed.** the frost samples a blurred copy of the scene, and that copy was taken in the middle of `openPanel` by rendering the whole scene into a texture. The first one now waits for the same tick as the shaders, and every open after that takes it directly again - the panel is never solid for a frame it should be glass.
- **a missing font label could take the game down.** `makeLabel` returns nothing when the panel font can't be built, and about a dozen labels were positioned without checking. They are all guarded now and a label that couldn't be built is simply absent.
- **the logo keeps its tint.** the tint program refuses to link on some drivers and the mark falls back to the accent colour, but the fallback also dropped the tint uniform when the program did link without it. A program that links is used.
- Bumped version to `2.29.3`.
# v2.29.1
- **the translation shipped without its glyphs.** the text is re-encoded through an id table that lives in the binary, and the fonts carry the glyphs at those ids - but the two are separate artifacts, and the `2.29.0` package went out with fonts from before the generator ran: they declared 95 glyphs and none of the 79 the panel needs for cyrillic and vietnamese, so every translated label was looked up, found missing, and drawn as nothing at all, on every platform. The fonts in the tree are the generated ones now, and two guards keep it from happening again: `tools/check-panel-glyphs.py` compares the two, cmake runs it on every configure so a tree whose fonts are stale can't build at all, and the script also takes built packages - the two assets below were checked with it before they were published. The panel additionally compares the fonts it actually loaded against its own table once at startup, so an install that is already mismatched reads in english instead of going blank, and says why in the log.
- Bumped version to `2.29.1`.
# v2.29
- **the log page stayed in english.** every line in the log is one of the mod's own status messages (`starting mode: …`, `host os: …`, `version check: …`) and those were never looked up, so a translated panel sat under an english log. A message is now translated as a format string and formatted afterwards, so its numbers land inside the translated sentence, and the dimmed background lines are still recognised in every language.
- **long log lines were cut in the middle of a letter.** the list cuts each line to 30 characters and counted them in bytes, so a cyrillic line lost its tail to a half-written character and drew as nothing at all - two rows of the log were simply blank. The cut counts characters now and only ever lands between them.
- **translated tutorial text wrapped at half width.** the card re-wraps a translated sentence, and that wrap counted bytes as well, so russian broke at about half the width it should and left the card half empty. The wrap now counts in tenths of a latin character, with cyrillic a little wider, so the card is filled the same way in every language.
- **the stage key label and the stage readout in the log were still english.** `key unbound` under the stage picker, and `stage 4: 16 ticks all | 8 ticks wave` in the log, are composed strings. Both are translated now, with the stage number and the tick counts placed by the translation.
- **russian drew nothing at all, and part of vietnamese with it.** the bitmap font renderer in cocos isn't out of date, it is *limited*: its glyph table is indexed by codepoint and holds 256 entries, so every cyrillic letter (U+0430 and up), the vietnamese tone marks (U+1EA1 and up), `ơ`, `ư` and the em dash are simply unreachable - no font file can ask for them, however complete its atlas is. The two panel fonts now carry those glyphs themselves: `tools/gen-panel-glyphs.py` walks the translation table, draws every codepoint the panel needs - poppins for latin, montserrat for the scripts poppins doesn't cover - into the existing atlases at the first free ids below 0x100, and writes `src/afterflow-wide-font.hpp` with one `{ codepoint, offset }` pair per moved glyph. Text is re-encoded through that table as the very last step before it reaches a label, english is untouched by all of it, and the generator stops the build if a language ever adds a letter it can't draw.
- **the settings page was half the size of the rest of the deck.** its rows were built at 0.32 against 0.58 for the stage names and 0.62 for buttons elsewhere, which is why nothing else looked wrong until you got there. The cells are back to two columns with `font` on a full width row of its own, and the type now matches the pages around it.
- **desktop text was unreadably small.** dropping the old 1.25x type multiplier had shrunk the whole deck, not just the settings page. Desktop gets its own multiplier back (`DESKTOP_FONT_BOOST`), and mobile keeps the size it settled on - the two are now separate constants, so fixing one can never move the other.
- **the `lang` cell did nothing.** `ui-language` was declared as an `enum` setting, and geode has no such type - its parser knows `title, info, button, bool, int, float, string, file, folder, rgb, color, rgba, keybind` and nothing else - so the setting never existed, every read came back empty and every click wrote to a setting that wasn't there. It's a `string` setting now, the language cycles, and the panel actually changes.
- **translated text rendered at a third of its size.** the fallback font is authored far smaller than the panel fonts - line height 17 against 51 and 82 - so the same scale drew tiny type. The deck now measures both fonts once and scales the fallback back up to match, per role, and everything that sizes a label by hand (page title, tab row, tick values, stage key and hint, log rows) goes through the same factor.
- **the wordmark is the brand, not a string to translate.** the big `afterflow` next to the logo is drawn letter by letter and picked up the fallback font with the rest of the panel, losing the display typeface; it now asks for the panel font explicitly in every language.
- **languages.** the panel can now be read in **english** (default), **spanish**, **vietnamese** or **russian**: a new `lang` cell in the settings tab cycles them live, and there's a matching `language` setting in the geode menu. The tabs, page titles, settings rows and their values, the stage names, the mode names, the status pill, the buttons, the log counters, the credits and the whole tutorial go through a translation table (134 entries), and anything without a translation falls back to english instead of drawing nothing. Because cocos' `bigFont` only carries ascii glyphs, the panel fonts carry every glyph the translations need (regenerated from the table, see above), so a translated panel draws in the same typeface and at the same size as english. Russian count nouns pick their word form by the number (`1 тик`, `2 тика`, `5 тиков`), and translated sentences are re-wrapped to fit the card instead of being cut at the english line breaks.
- **glass is the default look.** `ui-glass` now ships on, so a fresh install gets the frosted panel; the style cell still flips it back to classic at any time.
- **the tab row was the thing that never got smaller.** `log / stage / modes / settings` is laid out every time the page changes, and that pass pinned the labels at scale 1, throwing away the size they were built with - so the tab row drew at roughly 2.5x everything else on the panel and ignored the font scale setting completely. It now uses a real constant (0.44 of the display font) and follows the font slider like the rest of the ui, and the page title inside the card came down to 0.18 with it.
- **all panel text is 20% smaller.** every label in the deck was multiplied by a hidden 1.25x boost that only existed to keep the old look when the font slider moved, and that boost was the single biggest reason the ui read as too large. It is gone: the font scale setting now means exactly what it says.
- **the settings page got its hierarchy back.** the row labels (`glow`, `panel`, `font`, `style`), their values, the `theme` caption, the `+` / `-` steppers and the `import` / `export` / `tutorial` / `credits` buttons were all as loud as the page title, so the page read as one block of equally big text. They now sit at 0.32 of the body font and the caption at 0.18 of the display font, which keeps them at or under the page title (the display font is about 1.6x the body font per scale unit, so the old numbers were much closer in size than they looked).
- **the panel title follows the page.** every page of the deck now carries the same title in the same spot, and the title changes with the page (`log`, `stage`, `modes`, `settings`), so the card header reads the same way everywhere. It's a small caption rather than a second heading: it never gets wider than the highlight pill above it, and it follows the font scale setting like the rest of the text.
- **the panel scale grows the whole ui.** the ceiling of the panel scale setting sat right at the size of the screen, so past about 105% the panel couldn't get any bigger and nothing followed it. The limit now leaves room for the full 120%, so every control, card and label inside the deck scales with the panel, and the floating launcher follows it too.
- **mobile sizing.** on phones the deck now uses the whole safe area (100% instead of 97%) and the type is 93% of the desktop size.
- **the scale sliders stop at 120%.** both the panel scale and the font scale now go from their minimum up to 120%, and the font keeps the size it always had at the default setting.
- **the purple themes keep the stock logo.** `violet`, `grape` and `classic` sit right on the color of the logo art, so the mark stays in its own colors there instead of being flattened into the accent color.
- **glass carries the theme.** in glass mode every frosted surface is mixed with the accent color of the active theme, so each theme reads differently.
- **the credits are glass too.** the credits sheet is a frosted surface in glass mode instead of a flat card.
- **credits.** `sevend` is now `flsyze`, and `bare` joined for the liquid glass style.
- **crash fix.** the panel could crash the game when a scene was replaced while the overlay was still being set up: the mod walked the child array of a scene that was already destroyed, and cocos2d's `CCArray::objectAtIndex` doesn't bounds check, so it read freed memory. The overlay is now tracked by the mod itself instead of being searched in the scene, and a scene is only ever touched while a scene event guarantees that it is alive.
- **orbs aren't tapped twice.** the game fires every orb you're touching again when the button is pressed (the click orb boost). The mod only sends one press to the real game, but its own retap - the extra click the smart modes try inside the simulation - fired the same orb a second time, so the ghost jumped where you don't and dash orbs and the ufo became impossible. The boost now only belongs to the press the real game sees and happens at most once per orb.
- **orb buffering and the orb tab are gone.** the `modes | orbs` sub-tab and the whole orb buffering feature were removed: there's no longer an `orb buffer` setting, no per-orb tick window and no buffered click that waits for an orb to activate. The ghost still runs the real orb physics, so the orb alignment (the click that lands exactly on an orb) keeps working.
- **orb fidelity.** the ghost now walks orbs with the same rules the game uses for the player. The ring bookkeeping that decides whether an orb may fire is copied from the real player into the ghost before every simulation, so the ghost no longer re-jumps orbs the player already used and it keeps the click-orb boost a real press produces on an orb it's still touching. The mod used to block that second jump itself and to fake a click on every orb it touched, which is why orb runs only looked roughly right while normal ground and slope movement was exact.
- **one input source.** the orb path now uses the same simulated input schedule as every other path. The extra "click the orb" candidate, the delayed click variants and the auto-click are gone, so a click only ever happens where the schedule puts it.
- **glass ui.** the panel can render as frosted liquid glass now: a superellipse lens with exponential refraction, a 13 tap separable blur of the scene behind the panel, edge glow, a hover lift and a press squash. It's a port of the liquid glass renderer from the community fork (pr #35), and it is gpu only - the backdrop is captured into a render texture, nothing is written to disk or sent anywhere. When the shaders can't be built on a machine the panel falls back to a flat polygon approximation of the same look instead of drawing nothing.
- **style switch.** new `ui-glass` setting (default off, so nothing changes for anyone who doesn't ask for it) and a fourth cell in the settings tab, `style  glass` / `style  classic`. Tapping it flips the whole panel live and re-captures the backdrop; the glow, masks, shadows and every other surface follow it.
- **draggable highlight.** grab the accent pill in the panel header and pull it left or right: it rides your finger and the page switches the moment it crosses a tab, so you can scrub through log, stage, modes and settings in one gesture. The bar itself never reorders — it always reads `log, stage, modes, settings`.
- **the logo takes the theme.** the app icon in the panel header, the floating launcher and the pause button are recolored by a small shader from the active accent color, so they follow a theme switch or a custom accent color live instead of shipping one recolored png per theme. The art keeps its own shading (the tile, the frame, the cross and the cursor all scale with the theme), and if the shader can't be built on a machine the logo keeps its stock colors.
- **mobile.** the panel uses more of the screen (97% of the safe area instead of 86%) and can grow past the desktop size cap, and the whole ui font is 9% larger on android and ios on top of the font scale setting.
- **gd 2.2081 support.** the same tree builds against the geode 5.x line now, so 2.2081 gets its own package with every platform. The source picks the matching api through a build time flag: the scroll hook, the tick inputs, the update timeout and the play layer init all use the 2.2081 signatures there. The only thing the 2.2081 build doesn't have is the used-ring bookkeeping the 2.2091 bindings expose, so the orb fidelity fix stays a 2.2091 thing.
- **the updater picks the right package.** a release carries one package per game version and the in-game update now downloads the one that matches the game the build was made for, so a 2.2081 install never pulls the 2.2091 package.
- Bumped version to `2.29.0` (mod.json, version.txt, CMakeLists.txt).

# v2.2.81
- **scroll fix.** the panel used to take the mouse wheel even when it was closed, which is why scrolling stopped working once afterflow was installed. The overlay is only the mouse delegate while the panel is actually open now. So the level list, the editor and the rest of the game scroll normally again.
- The log scrolls on every tab, and the wheel works from anywhere over the panel instead of only over the log rows.
- **orb buffering.** an airborne click that would have missed now waits for the orb it was aimed at: the click is held and dropped on the first tick where it actually activates a ring and the ghost is still alive. New `orb-buffer-enabled` toggle and `orb-buffer-ticks` window (default 24 ticks, 1 to 60).
- **editor.** the panel, its keybinds and the buffering are fully disabled while the editor is open, and everything comes back when you leave it. A playtest started from the editor runs as a normal play level, buffer included.
- **stage keys.** every stage can have its own keybind now: `keybind-stage-tight` through `keybind-stage-raw` for the eight built in stages and `keybind-stage-c1` to `keybind-stage-c4` for the four custom slots. They are unbound by default, so nothing changes until you set one. Press a key anywhere to jump straight to that stage instead of cycling with f6, and custom slot keys stay dead while that slot is empty. Stage keys are read straight off the key press instead of going through the settings event, so the new delay is active on the very next input, and the `raw` stage can be selected from its key too (it used to be skipped because it counts as disabled).
- The stage tab shows a `key` button next to the hint line with the current stage's key on it. Tap it and the panel waits for a key press, then binds that key to the stage. Keys already used by afterflow (cycle, control panel or another stage) are refused, esc cancels and backspace clears the binding. Keys are ignored in the editor, the same as the cycle key.
- Bumped version to `2.2.81` (mod.json, version.txt, CMakeLists.txt).
- Built against geode `6.0.0` for geometry dash `2.2091` (mod.json `geode` and `gd` fields bumped). The keybind settings are written through the new v3 keybind setting api, the panel's scroll hook returns a bool, the tick inputs use `unfocus`, the update download timeout is an `asp::Duration` and the game hooks use the 2.2091 signatures.

# v2.2.7
- **rolled back to 2.2.5.** the whole gameplay side is the 2.2.5 code again. The prediction, the ghost players, the click buffer, the wave handling, the budgets and the sweep are all the exact 2.2.5 functions. So it plays like 2.2.5 again.
- **kept the modes tab.** the panel has a fourth tab now, one tile per game mode with the mode icon, the current ticks under it, `-5` / `+5` on the top row, `-` / `+` on the bottom row, tap the tile to put that mode back on auto and `all auto` to clear every mode. Wave still follows the stage ticks.
- A mode set to auto uses the stage ticks, so nothing changes unless you tune a mode.
- **mobile.** the overlay is no longer built while a scene transition is running, the panel waits for the real scene the same way 2.2.6 did, and it hides itself while a geometry dash popup is open so its touches stop fighting the alert.
- **mobile.** buffer players that fail to create now turn buffering off for that level instead of walking a null pointer, the collision logs and the ghost player are null checked, and the ios build no longer overrides the player effect calls ios doesn't have.
- **update check.** version.txt alone no longer triggers the update popup, the release tag for that version has to exist too, so a bumped version.txt with nothing published yet waits until the tag is pushed.
- Bumped version to `2.2.7` (mod.json, version.txt, CMakeLists.txt).

# v2.2.4

- **fix: ios crash at the end of the loading bar.** the panel was being built from `CCDirector::willSwitchToScene`, i.e. in the middle of the loading screen -> menu transition, and allocating fonts and sprites there is what kills ios. The overlay is now built on the next main thread tick, against whichever scene is running by then.
- [fix] the stage strip no longer dereferences a label that failed to create, and it is bounds checked against the stage label array.
- [fix] the version check no longer runs inside `$on_mod(Loaded)`; it fires once the menu layer is up. `setMouseEnabled` is desktop only now.
- Added startup breadcrumbs to the geode log (`load start`, `load complete`, `building overlay`, `overlay attached`, `menu ready`) so a crash on a platform we can't debug locally can be pinned to a stage.
- Added `tools/check-ios-linkage.py`, which checks a packaged `.geode`'s ios slice against a geode ios release.
- [build] the combined package is forced back to deflate. The `combine` action started defaulting to `--zstd` and the geode ios loader has no zstd, so the package extracted to nothing and the game said "no binary could be found for current platform". The action is pinned and a check step now fails the build if a package isn't deflate.
- You can drag the pause menu af button anywhere on mobile now, and the button glow follows the logo instead of drawing a circle around it.

# v2.4.1

- **mobile pause menu button**: android and ios now get an AF button in the pause menu, directly under the settings button and the same size as it. Tap it to open the control panel.
- The floating draggable af button is now off by default on mobile; turn it back on with the new "floating af button" setting.
- Keybind and terminal settings are now windows/mac only.
- [build] workflow now builds android32, android64 and ios, and still packages one combined `.geode` if ios fails.

# v2.4.0

- **auto-update in game**: the out-of-date popup now downloads, verifies and installs the new `.geode` itself, then restarts the game. No more browser round-trip.
- The update download shows a live progress panel with percentage, MB downloaded / MB total and current speed in MB/s.
- Downloads always resolve `releases/latest/download/afterflow.prsevend.geode`, so the updater no longer depends on the release tag naming scheme.
- Update installs use a safe write (temp file + rename), so an interrupted download can no longer leave a corrupt `.geode` behind.
- Added a 120s transfer timeout to the update download so a dead connection can't strand the progress panel.
- **config import / export**: the settings tab can copy the current gameplay tuning to the clipboard as JSON and paste it back, with clamping and a status readout.
- **game mode icons**: the settings tab shows the cube, ship, ball, ufo, wave, robot, spider and swing icons in your own colours, centred in their own row with a rounded backdrop. The icon for the mode you are currently in is highlighted, the rest dim.
- [fix] game mode icons no longer render inside the theme colour swatches.
- [fix] the newest log line is marked with a full-width accent row instead of a 3px vertical bar that looked like a text cursor.
- [fix] panel glow reduced from 7 rings at 8 alpha to 5 rings at 3 alpha, and the drop shadow softened from 120 to 72 alpha.
- [fix] panel shell is no longer crushed to near-black: the tint multipliers moved from `0.62/0.70` to `0.88/0.92`.
- [fix] smoother rounded corners everywhere (`SEGMENTS` 10 -> 24).
- [fix] `CMakeLists.txt` version was stuck at `2.3.0` while `mod.json` and `version.txt` said `2.4.0`.
- [build] a post-build step now clears geode's extracted-mod cache so a rebuild can never silently load a stale dll again. Disable with `-DAFTERFLOW_PURGE_UNZIPPED=OFF`.

# v2.29

- Redesigned the in-game panel: compact header, stage pills, all-mode/wave stat readouts, striped live log, translucent cards and softer pill buttons.
- New **ui customization** settings: primary color, secondary color, panel scale and font scale. Changes apply live while the panel is open.
- [fix] windows builds with clang-cl and ninja again; msvc-only flags and apple architectures are no longer applied to every platform.
- [fix] the packaged `.geode` now includes the bundled fonts and their license.

# v2.2.0

- New custom in-game control panel on **f9** with stage arrows, stage dots, a live log, copy log, close and a terminal shortcut.
- The panel pauses the game while open and resumes when it is closed.
- Added android and ios targets. Mobile gets a draggable **af** button that opens the same panel, and its position is saved between sessions.
- The panel uses bundled sora fonts, with `bigFont.fnt` as a fallback.
- F9 now opens the control panel instead of the terminal directly. Use the **terminal** button in the panel to open the log window.
- The live log keeps recent messages so the panel can show them and copy them to the clipboard.

# v2.1.6

- F6 now cycles stages from the windows powershell terminal and the linux kitty terminal. Windows handles f6 directly in the log viewer; kitty maps f6 to a cycle helper and keeps the raw-key fallback.

# v2.1.5

- Stage cycle feedback and terminal errors now go to the terminal log only. Afterflow no longer shows geode notifications; open the windows powershell terminal or kitty terminal to see the selected stage.

# v2.1.4

- F6 now cycles stages outside a level too. A notification shows the selected stage while in a menu or editor.
- [fix] linux/proton terminal not opening after v2.1.2 on some compositors such as cachyos/hyprland. The watcher now finds the wayland or x11 session itself instead of depending on a process named hyprland.
- [fix] macos package now includes the native dylib, so geode no longer reports `unable to find platform binary under the name "afterflow.prsevend.dylib"`.
- Linux users must update `afterflow-terminal-watch.sh` and `afterflow-terminal.service` along with the mod.

# v2.1.3

- [fix] windows terminal not showing.

# v2.1.2

Macos support

# v2.1.1

- [fix] terminal runtime files are now per-user (`/tmp/afterflow-<user>`), so switching Linux accounts no longer leaves stale triggers, close files or logs that stop the terminal from opening or make kitty open and close in a loop.
- The terminal watcher ignores a trigger that existed before it started, so a stale trigger from a previous session cant reopen kitty on login
- [fix] terminal not showing up when clicked on custom set userkeybind or f9.

# v2.1.0

- F6 and f9 are now real geode keybinds instead of hard coded non-changable set configs (i realized that people with 60% kbs dont have function keys so i "fixed" this.)
- First install comes with a tutorial that tells them how to change the keybinds for the terminal and the cycling
- The terminal toggle is no longer a hardcoded keyboard hook; it listens for the keybind setting press.

# v2.0.5

- Fixed ghost predictions and death effects running while paused

# v2.0.4

- Close terminal via F9 (Linux & Windows)
- [afterflow] terminal

# v2.0.3

- Fix visual (dash) orbs bugging
- Added 10f / 5f @ 60fps (stage 7)

# v2.0.2

- Added the version check. Reads `version.txt` on launch and when a level starts, at most every 10 minutes.
- If it differs from the installed version, the console and terminal say `out of date` with the release link, and the menu shows a `dismiss` / `update` popup. `update` opens your default browser.

# v2.0.1

- New purple diamond icon.
- Terminal, window class and log paths renamed.
- F9 opens kitty on linux/proton or cmd on windows.
- F6 works while the terminal is focused.

# v2.0.0

- Whole undetected revamp for afterflow (was previously afterglow/moonsky)

# v1.0.0

Inital release