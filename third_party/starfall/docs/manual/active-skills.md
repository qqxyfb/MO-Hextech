# Active Skills

[Manual home](../manual.md) · [Lua guide](lua.md)

## Skill slots and hotkeys

Set `Active.Slot=1` through `6` on a skill to request a position on the bar. The default, `0`, fills free positions. Explicit requests take precedence. The first registered skill wins a tie. Other claimants take the next free position, wrapping to fill gaps before spilling onto another page. Cooldowns and unmet conditions keep their slots. The upper left badge shows the key. The upper right shows the number of selected holders when several share the skill.

Players can edit these defaults in the same `[Starfall]` section of `keyboardmd.ini` as [direct control](actsp.md#direct-control).

```ini
[Starfall]
ActiveSkill.Slot1=Q
ActiveSkill.Slot2=E
ActiveSkill.Slot3=R
ActiveSkill.Slot4=T
ActiveSkill.Slot5=G
ActiveSkill.Slot6=V
ActiveSkill.NextPage=Tab
ActiveSkill.QuickCast=no
ActiveSkill.Priority=yes
```

Use a letter, a digit, F1–F12, Tab, Up, Down, Left, Right, Space, Shift, Ctrl or Alt. Use `None` to unbind a key. Keys apply to the visible page. Empty slots and single-page navigation leave native shortcuts available. With `Priority=no`, skill shortcuts work only during direct control. Direct control bindings take precedence while controlling a unit. Chat and the research panel suspend skill shortcuts.

Untargeted skills cast immediately. For a targeted skill, left-click to confirm or cancel with right-click, Esc or the same key. With `QuickCast=yes`, a hotkey casts at the pointer immediately if the target is valid. Clicking a skill button still uses normal targeting. Both modes use the same range, target and `Active.CastMode` checks.

## Active skills

Active skills share `[Starfall.PassiveTypes]` registration and passive ownership sources. Set `Trigger=Active` and use `Action` for one [instant result](passives.md), or `Actions` for an ordered list of result sections. A list can mix ordinary results with `RunScript`. Cooldown starts if any result succeeds. For example, a single `Heal` cast on a full-health unit leaves the skill ready.

Use `Action.Target=Self` for the caster and `Action.Target=Target` for a unit selected with `Active.Target=Unit`. Positional results can use `VictimLocation` for a selected cell, area center, or direction endpoint. An area cast supplies one center. Area damage follows the warhead rules. `ChronoTeleport` can use `Action.Destination=Target` for the selected location. A later result can use `Action.Target=Spawned` for units created earlier in the same cast.

The native [JumpTo](passives.md#vehicle-jump), [EjectPassengers](passives.md#passenger-ejection), StartUnitOrder and CancelUnitOrder commands require a direct `Action`. An active `Transform` with `Action.LandFirst=yes` can wait for landing and continue the result list on success. Active definitions exclude weapon/damage interception actions, `RandomActions`, event filters, Chance and Stack.Max.

Use `Condition.Formula`, `Condition.OwnerPower`, `Condition.SelfPowered`, `Condition.SelfMoving`, `Condition.SelfCloak`, `Condition.SelfDeployed`, `Condition.Nearby.*` and `Condition.StateDurationSeconds` to control availability. For example, `Condition.Formula=$(Self.Health <= Self.MaxHealth * 50%)` enables the skill at half health or below. Target variables in this condition refer to the caster's current aim. When no selected caster qualifies, the button stays visible in gray and cooldown continues. Both cast modes filter eligible casters, and the command checks each caster again before interrupting orders or applying results.

Set `TriggerAnim` to an animation ID to play it once on a successful cast. `TriggerAnim.Target=Self` (default) attaches it to the caster. `Target` attaches it to a selected unit or plays it at the chosen point, area center or direction endpoint. For targetless casts it uses the caster. `TriggerSound` plays at the caster and accepts a sound ID or `wav:` file path. Both fields are optional. A skill with only an animation or sound may omit its actions and still uses the normal targeting and cooldown rules. If actions are configured, at least one must succeed before either effect plays.

The following optional fields play on the caster, independently of `TriggerAnim.Target`. A shared skill can specify all three.

| Field | Caster | Value |
| --- | --- | --- |
| `Active.InfantrySequence` | Infantry | Plays one pass of any of the 42 native art sequences with frames on this type, including `FireUp`, `FireProne`, `SecondaryFire`, `Deploy`, `Die1` and `Cheer`. Only the displayed body frame changes. Firing, ammunition, deployment and health follow normal simulation. |
| `Active.VehicleAnim` | Vehicle | `Fire` plays the vehicle's own attack motion. Turretless SHP vehicles use their firing frames. Voxel vehicles use configured turret or barrel recoil. The skill issues no weapon attack. |
| `Active.BuildingAnim` | Building | Name of a native art slot to restart. Use `SpecialAnim`, `ActiveAnim`, `SuperAnim` (each also accepts the suffixes `Two`, `Three`, `Four`), `IdleAnim`, `PreProductionAnim`, `ProductionAnim`, `TurretAnim`, `LowPower`, or `SuperLowPower`. The building uses its damaged, garrisoned or normal art and the animation's own loop settings. |

For example, set `Active.InfantrySequence=Cheer` on a repair skill to make the engineer cheer after a successful repair. A missing gesture skips the gesture on that unit. If the caster animation is the entire skill, its button is gray when the caster has no matching animation.

A caster-animation-only skill with an infantry sequence preserves existing orders by default. Use `Active.InterruptOrders=no` to keep orders when combining the sequence with results. A new pose restarts playback and a saved game resumes it at the same frame. To fire a weapon as part of the skill, configure `FireWeapon` separately.

Infantry default to `FireUp` and vehicles to `Fire` when the art is available. Set either field to `None` to suppress that default. A skill defined solely with explicit caster animations only uses the listed categories. Buildings use their explicitly selected slot.

```ini
[ActiveSkillID]
Active.Name=(text)
; Button label. Supports Chinese text.
; Default: Skill ID

Active.Description=(text)
; Tooltip shown on hover or while aiming. Supports Chinese text and wraps to fit.
; Default: empty (hide the tooltip)

Active.Icon=(text or ID)
; PNG/PCX resource path.
; Default: built-in fallback

Active.Indicator.Texture=(PNG file path)
; Transparent PNG for the ground target preview. Area uses a ring; Unit/Point/Direction use a reticle.
; Default: built-in ring/reticle

Active.Indicator.Opacity=(number)
; Integer 0..100, applied to the texture alpha. Zero hides textured previews.
; Default: 90

Active.Indicator.Arrow.Texture=(PNG file path)
; Transparent PNG pointing upward, used by Direction skills.
; Default: built-in arrow

Active.Indicator.Arrow.Width=(number)
; Arrow width in world cells, decimal 0.1..8.
; Default: 0.75

Active.Indicator.Arrow.Head=(number)
; Top cap as an integer percentage of the arrow's trimmed image height; 1..98.
; Default: 25

Active.Indicator.Arrow.Tail=(number)
; Bottom cap percentage, 1..98. Head plus Tail must be less than 100.
; Default: 37

Active.CastMode=(Single or All)
; Single or All. Single picks the closest eligible selected caster, with unit ID as tie-breaker.
; Default: Single

Active.InterruptOrders=(boolean)
; yes / no. Accepted casts may stop current movement/attack orders.
; Default: no for caster-animation-only skills with Active.InfantrySequence, otherwise yes.
; An interrupting cast faces the chosen unit, point, area center or direction on success.
; Targetless casts and casts at the caster's position keep the facing. Buildings turn only if turreted.

Active.Target=(None, Unit, Point, Area, or Direction)
; None,Unit,Point,Area,Direction.
; Default: None

Active.Range=(number)
; Integer 0..128; zero unlimited for Unit/Point/Area. Must be zero for None/Direction.
; Default: 0

Active.Houses=(list)
; List Self,Allies,Enemies,Neutral,All; Unit target only.
; Default: all

Active.Radius=(integer cells)
; Required positive 1..128 for Area; otherwise must be zero.
; Default: 0

Active.Shape=(Circle)
; If supplied, must be Circle with Area.
; Default: circle behavior

Active.Distance=(integer cells)
; Required positive 1..128 for Direction; otherwise must be zero.
; Default: 0

Cooldown=(number)
; Nonnegative frames, independently tracked per holder.
; Default: 0

```

Cooling skill buttons show remaining game seconds rounded upward (`ceil(remainingFrames / 15)`). Positive fractions display at least `1`; the countdown disappears at zero. For a shared button, hide the countdown whenever any selected holder is ready; otherwise display the shortest positive remaining cooldown among selected holders. The countdown follows simulation frames, including game speed and pauses, and preserves PNG transparency. The tooltip displays only the configured description.

Casters must belong to the issuing player, hold the skill, be alive/on-map/outside transports, and be free of incompatible EMP, forced movement, sinking, or removal states. Invalid/duplicate/foreign commands are rejected. Unit targets obey relevant cloak/disguise visibility rules. Direction clicks cannot equal the caster's cell; the endpoint is shortened at the map edge.

Indicator PNGs are top-down source artwork, not pre-flattened isometric images. Drawing rotates them in world space and then applies the game's 45-degree orthographic map projection, including bridge/ground height. They are local overlays clipped to the tactical viewport, not terrain decals with per-pixel terrain occlusion. Transparent borders are trimmed using an alpha threshold of 16/255; keep any intentional padding inside the visible artwork. The default images are in `Starfall.mix` and can be overridden by `sfindicator_ring.png`, `sfindicator_target.png`, and `sfindicator_arrow.png` in the game directory, or by the per-skill paths above. Missing/empty custom images fall back to the packaged defaults; drawing failure falls back to lines. Invalid targets are tinted red. Images use the existing bounded presentation cache and are refreshed with that cache on reload.

The upward arrow is split vertically into head, middle, and tail after trimming. Width determines the uniform scale of both caps; only the middle stretches to cover the remaining distance. Short arrows omit the middle and crop the overlapping tail, then the bottom of the head if necessary, preserving cap proportions and the endpoint. Supply straight parallel rails in the middle band so extension does not elongate decorative chevrons. These settings do not change skill range, hit geometry, commands, or network state.

Same-ID skills share a UI button in mixed selection. All mode issues separate casts for eligible selected holders. Left click confirms a target; right click cancels. A successful native action, persistent-state change, or task scheduling can count as callback success; returning `true` from Lua alone does not. Cooldown starts on reported success. `Active.InterruptOrders=yes` interrupts after caster/aim validation and before running the script, so a script that ultimately makes no change can still have interrupted orders.

Range/caster rings rotate once every 6 seconds in the world plane before projection, keeping the ground footprint and radius fixed. Target reticles loop a 1.5-second elastic scale sequence (90% contraction, 112% overshoot, then settling at 100%) around their existing center. A local monotonic clock drives both animations independently of game speed; they do not alter targeting, simulation state, random numbers, or network commands. Valid indicator textures, including custom PNGs and arrows, are tinted bright blue (`#40A8FF`) while retaining alpha and brightness detail. Invalid targets remain red. Arrow head/tail geometry is not animated.

**Complete active example**, assuming `MTNK` exists:

```ini
[Starfall.PassiveTypes]
0=SF_Recall

[MTNK]
Starfall.Passives=SF_Recall

[SF_Recall]
Trigger=Active
Active.Name=Recall
Active.Target=Point
Active.Range=12
Active.CastMode=Single
Cooldown=300
Action=RunScript
Action.Script=Recall.lua
Action.Function=onCast
```

`Recall.lua`:

```lua
return {
    onCast = function(ctx)
        if ctx.self and ctx.self:alive() and ctx.point then
            ctx:action("ChronoTeleport", {
                Target = ctx.self, Destination = ctx.point, SearchRadius = 3,
            })
        end
    end,
}
```

For Area, `ctx.area={center=point,radius=...}`. For Direction, `ctx.point` is the projected endpoint and `ctx.direction={x=...,y=...}` is the unit direction vector. Copy any of these values into task data if delayed callbacks need the original aim.

