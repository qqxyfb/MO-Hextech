# ArtSp visual effects

[Manual home](../manual.md)

## Unit status indicators

Configure each indicator on a passive. A passive containing only these fields needs no trigger. Indicators read existing state without changing it. The default progress bar matches the native health bar. Infantry use 8 pips (18×4), vehicles and aircraft use 17 (36×4), and buildings use a diagonal row along the roof. Buildings show the number just outside the lower-left end of the health bar and place the first buff icon just above and to the left of that end. Additional icons follow the bar up and to the right. One bar and one number win independently by highest priority. The next eligible indicator returns when its predecessor expires.

```ini
[Growth]
StatusBar.Value=$(This.Stack)
StatusBar.Max=10
StatusNumber.Value=$(Self.Rank+1)
Buff.Icon=sfrdefault.png
Buff.Name=Growth
Buff.Description=Each stack increases speed.
```

| Fields | Behavior |
| --- | --- |
| `StatusBar.Value`, `StatusBar.Max` | Constants or formulas. The maximum defaults to 100. Clamp the ratio to 0–1 and hide the bar for a nonpositive maximum. |
| `StatusBar.Frame`, `StatusBar.Texture`, `StatusBar.Color` | Native-size frame and fill. Reveal the fill from the left. Set an RGB color to replace the default blue when no custom texture is supplied. |
| `StatusNumber.Value`, `StatusNumber.Frame`, `StatusNumber.Color` | Round down the value or formula and center the number over the frame. |
| `StatusNumber.FontSize`, `StatusNumber.TextOffset` | Font size 8–32 (default 12) and relative text offset in pixels. |
| `StatusBar.Offset`, `StatusNumber.Offset` | X,Y in pixels. Positive values move right and down. |
| `Buff.Icon`, `Buff.Name`, `Buff.Description` | Borderless icon with hover text. Transparent pixels remain clear. One icon per passive. |
| `Buff.ShowStacks`, `Buff.ShowDuration` | Both default to yes. Stacks above one appear in the corner. A dark mask grows as a temporary grant expires. |
| `Buff.Display` | `Active` (default) follows WhileState activation. `Owned` shows the icon while held. Event passives display while held. |

Each prefix (`StatusBar`, `StatusNumber`, `Buff`) supports `.Priority` (default 0, highest first) and `.Audience` (`Self`, `Allies` including self, `All`). Vision and cloaking rules still apply. The bar and number appear only while the unit is selected. Hovering alone does not show them.

Under `[AudioVisual]`, set `.Audience` (default `Self`) on `StatusBar`, `StatusNumber` and `BuffIcons`. Only icons use `BuffIcons.Display` (`Selected` by default, `Hover`, `SelectedOrHover` or `Always`). Use `StatusBar.Color` and `StatusNumber.Color` for RGB defaults. `BuffIcons.Size` (8–64), `BuffIcons.Spacing` (0–32), and `BuffIcons.MaxCount` (1–24) default to 16, 2 and 6. Extra icons collapse into a count. For global artwork, replace the files by name. `sfbar.png` and `sfbarfill.png` are 36×4. `sflevel.png` is 18×18. Individual overrides accept loose or MIX-based PNG and PCX files.

Passive formulas can also read `This.Count` (progress toward Condition.Count), `This.TriggerCount` (successful activations), `This.Cooldown`, `This.RemainingCooldown`, `This.Duration` and `This.RemainingDuration`. Times are in frames, and a permanent grant has duration −1. `Self.Passive.ID.Stack` and `Self.Passive.ID.Count` return zero if the named passive is absent. Indicators read live holder values, without an event target or damage snapshot.

## Scaled voxel projectiles

Set `Voxel.FastScale=yes` on a voxel projectile type in rules. Default: `no`. It rounds the displayed scale to the nearest 10 percentage points (minimum 1%) and reuses scaled images of matching native poses. The native renderer uses 32 horizontal facings. Pitch and HVA frames remain visible, and the projectile moves every frame. Damage, piercing radius and explosion spread use the exact launch scale.

## Vehicle turret models

Set these keys on a single-turret VXL vehicle in `rulesmd.ini` or the map. Each basename selects both its `.vxl` and its matching `.hva` from the game files or MIX archives. The body keeps its own art.

```ini
[HTNK]
Turret=yes
TurretModel=GTNKTUR
BarrelModel=none
```

| Key | Meaning |
| --- | --- |
| `TurretModel` | Replacement turret basename without an extension. Omitted or empty uses the native turret. |
| `BarrelModel` | Replacement barrel basename. Omitted or empty uses the native barrel. Use `none` when the turret includes the barrel or should have no separate barrel. |

The vehicle supplies facing, turret placement, barrel elevation, recoil and the animation frame. A static single-frame HVA works for a rotating turret. Each HVA must match its VXL's sections. If either configured part fails to load, both parts revert to the vehicle's original art and `Starfall.log` names the failed resource. Gunner/IFV, gattling, charge turrets, multiple-turret and alternate no-spawn art use their native models. For muzzle alignment, adjust the existing weapon FLH in the vehicle's art.

Lua recipes accept the same keys. For example, `ctx:registerType("HTNK", {TurretModel="GTNKTUR", BarrelModel="none"})` creates or reuses a Rhino variant with the Grizzly turret. Models are chosen per type and restored after loading a save.

## Cloaked silhouettes

Fully cloaked, undetected enemy infantry and vehicles can show a faint silhouette in the current player's visible terrain. Native selection, targeting, detection, and allied visibility still apply. Set these keys in rulesmd.ini or the map.

```ini
[AudioVisual]
Cloak.Visible=no
Cloak.Opacity=60%

[MTNK]
Cloak.Visible=yes
```

`Cloak.Visible` on a unit type overrides the global default in either direction. Omission inherits the default. Opacity is global, from 0% (hidden) to 100% (full native cloak silhouette).

## Unit labels

Set `TipsLabel` on an infantry, vehicle, aircraft or building type in `rulesmd.ini`. A map can override the label in the same type section. Each visible instance displays the text above its health bar, even when unselected. The label has a blue-black background and light lettering. Leave it empty or omit it to hide the label.

```ini
[MTNK]
TipsLabel=灰熊坦克
```

## Continuous beams

Add one line to the existing weapon section in `rulesmd.ini`. For example, the Tesla coil's regular electric weapon uses this setting.

```ini
[CoilBolt]
ContinuousBeam=yes
```

ArtSp is included in `Starfall.dll`. Configure each weapon ID separately, including elite or overcharged weapons.

```ini
[WeaponID]
ContinuousBeam=(boolean)
; Keeps a supported beam visible between shots at the locked target.
; Default: no
```

The weapon must have `IsLaser=yes`, `IsElectricBolt=yes`, or `IsRadBeam=yes`. When multiple flags are enabled, ArtSp selects laser first, then electric bolt, then radiation beam. An unsupported weapon is reported in `Starfall.log`. ArtSp reads the weapon's existing flags and colors directly.

| Existing weapon flag | Appearance during reload |
| --- | --- |
| `IsLaser=yes` | A steady line using the laser's color or the firing house's color. |
| `IsElectricBolt=yes` | A flickering arc that follows both endpoints and uses the bolt colors. |
| `IsRadBeam=yes` | A traveling wave using the beam color and amplitude. Its phase continues across shots at the same target. |

The first actual shot at the firer's locked unit or building establishes the beam. The muzzle and aim point follow their units between shots. Losing detection of the target, leaving range, switching targets, deactivation or stopping ends the connection. A new target requires a new shot. Each successful `MultiShot` branch also holds a beam on its own target during reload. Losing one secondary target breaks only that beam. Its replacement connects on the next actual volley. Ground fire keeps its normal shot visuals. The weapon continues to spend ammunition and deal damage on its usual firing schedule. After loading a save, the next shot establishes the visual lock again.

## Weapon tracers

To draw a tracer for each shrapnel fragment, set `Tracer` on the child weapon named by `ShrapnelWeapon`. Each fragment starts at the impact point and aims at its own target. `Tracer.Every` counts launched fragments. This also works with native ground shrapnel when air targeting is disabled.

ArtSp is included in `Starfall.dll`. A tracer draws a short, moving streak between the muzzle and the point aimed at when a weapon fires. Set the weapon and firing interval in `rulesmd.ini`. Define the visual style in `artmd.ini`. Several weapons can reference the same section directly.

For a golden tracer on the first, fourth and seventh M60 rounds, add this to `rulesmd.ini`.

```ini
[M60]
Tracer=RifleGold
Tracer.Every=3
```

Add the matching section to `artmd.ini`.

```ini
[RifleGold]
Gradient=no
Color=255,205,96
TailColor=210,92,28
Length=96
Width=2
Speed=192
```

### Weapon settings in rulesmd.ini

```ini
[WeaponID]
Tracer=(art section ID)
; Names the tracer style. Omit to disable the effect.

Tracer.Every=(positive integer)
; Distance in shots between visible tracers.
; Default: 1; range: 1..2147483647
```

Each unit counts its shots separately for each weapon. Each round in a native burst counts once. When a shot produces extra targets through `MultiShot`, all successfully launched extra rounds share the original shot's tracer decision.

### Style settings in artmd.ini

```ini
[StyleID]
Gradient=(yes or no)
; Set yes to blend from TailColor to Color and fade the tail into the background.
; Default: no, use the opaque Color value for the entire streak.

Color=(red,green,blue)
; Solid line color, or head color with Gradient=yes.
; Default: 255,205,96; each channel: 0..255.

TailColor=(red,green,blue)
; Tail color with Gradient=yes.
; Default: 210,92,28; each channel: 0..255. Validated when Gradient=yes.

Length=(integer, leptons)
; Maximum visible length. One cell is 256 leptons.
; Default: 96; range: 1..4096.

Width=(integer, pixels)
; Line width.
; Default: 2; range: 1..8.

Speed=(positive integer, leptons per game frame)
; Visual travel speed.
; Default: 192; range: 1..2147483647.
```

The endpoint stays fixed if the target moves. For an instant `Inviso` projectile with `FlakScatter`, the endpoint uses the projectile's scattered location. The streak ends at its recorded point even when the weapon uses a curved or tracking projectile. Damage and impact timing follow the weapon. Only currently visible cells show the effect. Up to 512 streaks can be active at once. Loading a save clears existing streaks and restarts the visual shot counters. A missing style or an invalid setting is reported with its weapon and style ID in `Starfall.log`. The weapon continues to fire.
